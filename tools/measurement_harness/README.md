# Harness de medição

Agentes usam este diretório para repetir as mesmas contas antes e depois de uma mudança. O processo só lê os arquivos que você passa e só escreve dentro de `--work-dir`. Ele não inicia o Veyra, não abre configuração de usuário e não altera driver, relógio, persistência ou formato de captura.

As contas de GPU repetem o código do produto:

- `graphExecutionSpanMs` em `include/veyra/diagnostics/FrameMetrics.h`
- `enhancementProcessingMs` em `include/veyra/diagnostics/EnhancementProcessingTime.h`
- o P95 de `veyra::engine::TimingWindow` em `include/veyra/engine/TimingWindow.h`
- a luma BT.709 e o SSIM 8×8 de `scripts/acceptance/sr-visual-metrics.py`
- o CSV `veyra-frame-trace/1`, lido por `tools/frame_analyzer/veyra_frame_analyzer.py`

O relatório sai em `report.json`, schema `veyra-measurement-harness/1`.

## Como rodar

Na raiz do repositório, com Python 3.10+ e NumPy:

```bash
python3 tools/measurement_harness/test_harness.py
python3 tools/measurement_harness/harness.py self-check --work-dir /tmp/veyra-measure-self-check
python3 tools/measurement_harness/harness.py measure \
  --work-dir /tmp/veyra-measure-run \
  --trace /caminho/privado/frames.csv \
  --log /caminho/privado/veyra.log \
  --telemetry /caminho/privado/telemetry.csv \
  --reference /caminho/privado/reference.ppm \
  --candidate /caminho/privado/candidate.ppm
```

`--work-dir` é absoluto, fica fora da árvore do código, fora de `/tmp` puro, de `/etc`, `/usr`, `/proc`, `/sys` e do diretório home, e não pode ter `AppData`, `Program Files` ou `VeyraVirtualCamera` no caminho. O harness cria o diretório em modo `0700` e troca `report.json` por rename. Entradas podem ser lidas de outro lugar; a saída não vai para junto delas.

Cada execução de teste fica abaixo de 300 segundos. O self-check gasta cerca de 150–200 ms num loop só para o medidor de CPU se mover, e marca `synthetic: true`. Esses números são uma prova aritmética, não uma medição de placa ou de jogo.

Imagem aceita PPM binário P6 com maxval 255. PNG só entra se Pillow estiver instalado. Esta imagem de nuvem tem NumPy e não tem Pillow.

## O que cada número significa

### Latência de frame (`frame_latency`)

Vem do trace privado. O relógio do host tem 10 milhões de ticks por segundo. O analisador existente monta os intervalos; o harness só copia as chaves abaixo e deixa a definição do lado.

| Campo | Significado |
| --- | --- |
| `output/ingress_to_present_return` | Do carimbo de chegada até o retorno do Present. Latência de software. |
| `output/process_to_present_return` | Do carimbo de processo do motor até o retorno do Present. |
| `output/present_api` | Tempo dentro da chamada Present, da entrada ao retorno. |
| `output/observed_ready_to_present` | Da observação de “pronto” na CPU até a entrada do Present. A GPU pode ter terminado antes. |
| `output/source_a_to_present_return` | Da chegada do extremo A do par até este Present. Inclui a espera do par. |
| `output/present_entry_interval` | Intervalo entre entradas de Present sucessivas. |
| `output/present_return_interval` | Intervalo entre retornos de Present. |
| `output/real_present_entry_interval` | O mesmo intervalo, só nos frames reais. |
| `source/ingress_interval` | Intervalo entre chegadas de fonte aceitas. |
| `source/ingress_to_process` | Da chegada ao carimbo de processo. |
| `source/graph_submit` | Milissegundos gravados no único evento `Submitted`. |
| `source/decode_ready_to_process` | Do carimbo de decode ao processo, quando os dois existem. |

`rate_fps` é o inverso da média desses intervalos no trecho steady. Não é taxa do painel.

`--warmup` tira os primeiros segundos de cada sessão. Aqui o padrão é 0 para um trace curto ainda produzir número. O analisador sozinho usa 2 segundos:

```bash
python3 tools/frame_analyzer/veyra_frame_analyzer.py frames.csv --output-dir /tmp/veyra-measure-run/analyzer
```

A distribuição linear (`min`, `mean`, `p50`, `p95`, `p99`, `max`) é a do analisador. `timing_window_p95` é o índice `(n - 1) * 95 / 100` do `TimingWindow`, sem a janela de 1200 amostras e sem expiração por idade. Lista vazia vira `null`. No aplicativo, a janela vazia devolve 0, e esse 0 não é uma duração medida. A janela ao vivo também não é limpa quando a revisão de configuração muda; uma linha antiga de log pode ainda carregar a configuração anterior.

### Tempo por estágio (`stage_time`)

Cada evento `Gpu` com nome de estágio entra em `per_stage_ms` pelo campo `ms` do trace.

`enhancement_processing_ms` junta os ticks de Flow, Sr, Nr, NrLayer0–3, Residual, FgBatch, Aa, Beauty, BeautyDetect e HUD. Intervalos sobrepostos ou encostados contam uma vez. Color precisa estar `Measured`; se todos os estágios de enhancement estavam desligados, o valor é 0. Fg1–Fg7, ColorNode, VideoDenoise, Blit e VideoHdr ficam de fora dessa soma. Um estágio `Unavailable` ou com frequência diferente anula o frame inteiro.

`graph_execution_span_ms` é o menor begin até o maior end dos estágios medidos estritamente antes de Blit (Color até VideoDenoise), no mesmo relógio de fila. O vão entre dois estágios entra nesse envelope; enhancement não preenche vão. Blit, VideoHdr, camadas, nós e HUD não esticam o envelope, mesmo que o tick deles passe do fim. Uma frequência diferente ou um intervalo invertido anula o envelope.

Somar os `ms` dos estágios conta duas vezes a camada de NR que já está dentro do slot Nr. O self-check trava o caso: Nr 3 ms com NrLayer0 aninhado de 2 ms mais Flow 1 ms dá enhancement 4 ms, e o envelope com Color 1 ms dá 5 ms. O Blit de 0,2 ms fica fora.

O nome do estágio manda. A lista numérica antiga dentro de `veyra_frame_analyzer.py` (`GPU_STAGES`, comentário do commit `c6633121`) não tem `VideoDenoise`, então o índice de Blit lá é uma unidade menor. Um trace novo grava o nome. O teste `test_legacy_numeric_stage_ids_are_shifted` quebra se essas duas listas voltarem a coincidir sem alguém atualizar este texto.

### Qualidade de imagem (`image_quality`)

É o erro entre duas imagens que você entrega, no mesmo tamanho.

| Campo | Significado |
| --- | --- |
| `changed_pixels` | Pixels em que algum canal RGB difere. |
| `max_channel_diff` | Maior diferença absoluta de canal, em níveis de 8 bits. |
| `mae_rgb`, `mse_rgb`, `psnr_rgb` | Erro médio, erro quadrático e PSNR nos três canais. |
| `mse_y`, `psnr_y`, `mae_y` | O mesmo na luma codificada BT.709 (`0.2126, 0.7152, 0.0722`), sem converter para luz linear. |
| `psnr_y_capped_100` | Igual a `psnr_y`, exceto que luma idêntica vira 100, que é o número impresso por `sr-visual-metrics.py`. `psnr_y` fica `null` nesse caso. |
| `ssim8x8` | SSIM de população em blocos 8×8 sem janela gaussiana, com C1 `6.5025` e C2 `58.5225`. Imagem menor que 8×8 deixa o campo `null`. |
| `gradient_mae_y` | Média do módulo da diferença de gradiente da luma, como no script de SR. |

Isso descreve distância até a referência. Não é nota subjetiva, não diz se o NR ficou melhor e não autoriza mudar o padrão do produto.

### CPU (`cpu`)

No Linux o medidor lê `/proc/stat` e `/proc/<pid>/stat` em dois instantes.

`process_cpu_percent_of_one_core` vale 100 quando o processo ocupou um núcleo lógico o tempo todo. Pode passar de 100. `machine_cpu_percent` é `100 * (1 - (idle+iowait) / soma dos oito primeiros campos de cpu)`. `rss_kib` é o VmRSS.

`--cpu-pid` aponta outro processo. Sem isso, a amostra é o próprio Python. `--cpu-burn` segura um loop neste processo e grava `synthetic_burn: true`. Amostra curta segue o tick do kernel, em geral 10 ms.

### GPU (`gpu`)

Se `nvidia-smi` existir, a única invocação é uma consulta:

`nvidia-smi --query-gpu=name,utilization.gpu,utilization.memory,memory.used,memory.total --format=csv,noheader,nounits`

Isso é ocupação do adaptador no instante da consulta. Não é timestamp D3D12, não é o contador PDH “GPU Engine” do Veyra e não separa o processo. `changed_driver_settings` fica falso. `d3d12_timestamps_measured` fica falso sempre: este processo não cria fila D3D12.

### Log e telemetria

`--log` lê linhas `player-timing`, `frame-rate`, `display-latency`, `display-stats` e conta `gpu-stage-stall`. Valor negativo é o sentinela de “ausente” (o motor imprime `-1` quando a média de enhancement não existe) e sai da conta.

Uma linha `player-timing` já é um agregado de janela. A média no relatório é a média dessas linhas, não um P95 novo por frame. `enhancementProcessingMs` nessa linha é a média do dashboard. Os campos `*P95Ms` já são P95 do `TimingWindow`. `entryAbsP95Ms` e `returnAbsP95Ms` são desvio do relógio de mídia, no texto do próprio motor.

`display-latency` é a estatística DXGI do Present até o vblank que mostrou o quadro, em presents VSync e Automatic DXGI. O próprio log diz que não é medição de fóton.

`--telemetry` resume o `telemetry.csv` do amostrador de diagnóstico do Windows (`cpu_total`, `cpu_veyra`, `gpu_*`, `nv_*`, `submit_fps`, `low1_fps`, …). `cpu_veyra` é o processo Veyra naquele amostrador. `submit_fps` é taxa de submissão, não FPS do painel.

## A/B do overlap de captura com VFG

O fork lê o próximo quadro de captura enquanto o par VFG atual ainda está na GPU. A preferência `vfgOverlapCapture` nasce ligada. Para o lado antigo da comparação, grave `vfgOverlapCapture` como falso nas preferências do player, ou arranque esse processo com `VEYRA_VFG_OVERLAP=0`. `VEYRA_VFG_OVERLAP=1` força o overlap. O harness não escreve essa preferência nem o ambiente: cada corrida é um processo à parte, e `compare-runs` / `compare-hosts` continuam a ser a diferença entre as duas pastas.

## O que este harness não mede

Estes quatro limites valem em qualquer máquina e aparecem em `limits`:

1. Timestamps D3D12. Só são lidos se o trace já os trouxer. Os testes de GPU do produto (`veyra` com `GpuTimer`, `tests/integration/GpuTimingTests.cpp`) continuam sendo build Windows.
2. Latência até o olho, HDMI ou fotodetector. O trace para no retorno do Present. O log DXGI, quando existe, para no vblank.
3. Qualidade dos modelos NR, SR, FG ou XeSS. Nenhum modelo é carregado nem executado.
4. Configuração de usuário e driver. Nada é gravado nesses lugares.

Captura física, câmera virtual OBS, áudio e o aplicativo Qt também não rodam daqui. O trace, o log e o CSV de telemetria precisam ter sido gravados num Windows com o produto, em diretório privado, com `VEYRA_PRIVATE_FRAME_TRACE_FILE` e `VEYRA_PRIVATE_FRAME_TRACE_MS` como em `docs/PRIVATE_FRAME_TRACE.md`.

## O que a nuvem Linux desta rodada não mediu

Verificado neste host (sem `/dev/dri`, sem `/sys/class/drm`, sem `nvidia-smi`, sem Pillow):

| Medida | Por que não sai daqui |
| --- | --- |
| Timestamp de estágio na GPU do produto | Não há dispositivo D3D12 nem fila para consultar. |
| Ocupação, VRAM, clock, potência e throttle da GPU | Não há NVML, PDH nem nó DRM. O relatório marca `host_gpu_utilization` como indisponível. |
| `cpu_veyra` e o restante do `telemetry.csv` | O amostrador é Windows. O `/proc` daqui mede o Python do harness, ou o pid que você passar. |
| `presentToScanout*` | Exige swap chain DXGI. |
| Latência de placa de captura, tela ou cabo | Não há hardware de captura nem display. |
| Erro de imagem de um frame passado por NR/SR/FG | Não há runtime NVIDIA/AMD nem modelo. O PPM sintético do self-check só confere a conta. |
| PNG | Pillow não está instalado. Use PPM P6. |

O self-check ainda passa neste host: a aritmética do trace sintético, o par PPM e a amostra `/proc` com burn não dependem de GPU.
