# Harness de medição

Agentes usam este diretório para repetir as mesmas contas antes e depois de uma mudança. O processo só lê os arquivos que você passa e só escreve dentro de `--work-dir`. Ele não inicia o Veyra, não abre configuração de usuário e não altera driver, relógio, persistência ou formato de captura.

As contas de GPU repetem o código do produto:

- `graphExecutionSpanMs` em `include/veyra/diagnostics/FrameMetrics.h`
- `enhancementProcessingMs` em `include/veyra/diagnostics/EnhancementProcessingTime.h`
- o P95 de `veyra::engine::TimingWindow` em `include/veyra/engine/TimingWindow.h`
- a luma BT.709 e o SSIM 8×8 de `scripts/acceptance/sr-visual-metrics.py`
- o CSV `veyra-frame-trace/1`, lido por `tools/frame_analyzer/veyra_frame_analyzer.py`

O relatório sai em `report.json`, schema `veyra-measurement-harness/1`.

## Quick start (English)

**Original Veyra vs this fork, easiest route:** in the app, open Settings > Compare with original. Choose the original `veyra_qml_ui.exe`, press **Open original** and **Measure**, close it, then press **Measure this build**. The page shows both sides and the difference, and writes a session folder in `Documents\Veyra Compare\` in the layout below. The app samples per-process CPU and working set and a query-only `nvidia-smi` row once a second. When PresentMon is installed, it also records PresentMon.

**End-to-end delay (controller to screen) for both apps:** at the bottom of the same page, the **Slow-motion delay test** reads a phone slow-motion clip per app, finds each press and the first screen change after it, and writes the trials you keep to `<side>/photon-camera.csv`. That fills `phone_camera_click_to_photon_ms` in the table and in `compare-hosts`. See [docs/SLOWMO_DELAY_TEST.md](../../docs/SLOWMO_DELAY_TEST.md).

**Same thing from a terminal**, in one command (60 s per side by default):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\measurement_harness\compare-veyra.ps1 `
  -OriginalExe 'C:\Program Files\Veyra\veyra_qml_ui.exe' -ForkExe 'D:\VeyraFork\veyra_qml_ui.exe'
```

`compare-veyra.ps1` opens each install (unless `-NoLaunch` is passed) and waits for Enter so you can set up the same input. It then runs `collect-compare.ps1` for the original and for the fork, and writes and opens `host-compare.md`. Options: `-Seconds`, `-WorkDir`, `-PresentMon`, `-StartDelay`, `-NoOpen`, `-Python`.

**Full report for any session folder** (from the app or the script). `--original` and `--fork` default to `<work-dir>/original` and `<work-dir>/fork`:

```powershell
py -3 tools\measurement_harness\harness.py compare-hosts --work-dir "C:\Users\me\Documents\Veyra Compare\2026-12-06_10-00-00"
```

**Picture quality, original vs this fork.** The same page has a *Picture quality* section. Pause the game, then with the original Veyra showing the paused frame press **Grab original**, bring its video to the front during the start delay, close it, start the capture in this build on the same frame and press **Grab this build** (close Settings during the countdown). Each grab reads six frames of the program's window from the screen with DXGI Desktop Duplication, keeps the one most like the others and writes `image-quality/original.png` / `fork.png`. With both there the app scales the larger grab to the smaller size, finds the integer offset with the best normalised cross-correlation (±24 px), crops to the overlap and writes `aligned-original.png`, `aligned-fork.png`, `difference.png`, `image-quality.json` (schema `veyra-image-quality/1`, also embedded under `image_quality` in `in-app-compare.json` and `host-compare.json`) and `image-quality.md`.

Numbers: Gaussian SSIM (11×11, σ 1.5) and PSNR on BT.709 coded luma, changed pixels (> 3 levels), and per picture the Laplacian variance (sharpness), mean Sobel gradient (edge strength), Immerkær noise estimate, mean luma, luma standard deviation, Hasler–Süsstrunk colourfulness and clipped / crushed pixel shares. A change counts only above the unit floor, 2% and the frame-to-frame spread of both grabs. They are proxies, not perceived quality: SSIM/PSNR say how alike the pictures are, not which is better; sharpness also rises with over-sharpening, and the noise estimate counts fine texture. Desktop Duplication shows what Windows composes, so a difference made only by the display hardware's own scaler (PresentMon "Hardware Composed") may not appear. On an HDR desktop the PNGs are PQ-coded.

Recompute a session's numbers (Pillow reads the PNGs; `--original`/`--fork` also take P6 PPM):

```powershell
py -3 tools\measurement_harness\harness.py image-quality --work-dir "C:\Users\me\Documents\Veyra Compare\2026-12-07_10-00-00"
```

It writes `image-quality/image-quality-check.json` with an `app_agreement` block against the app's file. The rules live in `include/veyra/diagnostics/ImageQuality.h` and `image_compare.py`; `tests/unit/ImageQualityTests.cpp` and `test_harness.py` check both against the same values.

The rest of this file (in Portuguese) defines every number, as well as the trace, log and image tools.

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
python3 tools/measurement_harness/harness.py export-run \
  --work-dir /tmp/veyra-latency-run \
  --input /caminho/privado/diagnostico \
  --warmup 0
python3 tools/measurement_harness/harness.py compare-runs \
  --work-dir /tmp/veyra-latency-compare \
  --before /tmp/veyra-latency-before/latency-run.json \
  --after /tmp/veyra-latency-after/latency-run.json
python3 tools/measurement_harness/harness.py compare-hosts \
  --work-dir /tmp/veyra-host-compare \
  --original /tmp/veyra-host/original \
  --fork /tmp/veyra-host/fork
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

## Latência por estágio

`export-run` lê um trace `veyra-frame-trace/1`, um log do motor, uma pasta de diagnóstico (`raw/trace.csv`, `raw/veyra-log.txt`) ou um zip dessa pasta. Escreve só em `--work-dir`: `latency-run.json` (schema `veyra-latency-run/1`) e `latency-run.md`. O `report.json` do `measure` continua no schema `veyra-measurement-harness/1`.

`compare-runs` lê dois `latency-run.json` e escreve `latency-compare.json` (schema `veyra-latency-compare/1`) e `latency-compare.md`. O delta é o depois menos o antes, em milissegundos. Delta nulo significa que os dois lados não são o mesmo tipo de número.

Os quatro estágios, nesta ordem, são `capture`, `decode`, `enhance` e `present_return`. Cada um traz `distribution` com `samples`, `min`, `mean`, `p50`, `p95`, `p99`, `max` e `timing_window_p95`. `p50`/`p95`/`p99` são os quantis lineares do analisador de frames. `timing_window_p95` é o índice `(n - 1) * 95 / 100` do `TimingWindow` aplicado a essa mesma lista. Lista vazia deixa esses campos `null`.

| Estágio | O que entra quando o trace tem amostra | O que não entra |
| --- | --- | --- |
| `capture` | Relógio do host, do carimbo de chegada `CaptureCard` até o carimbo de processo, em frames aceitos e steady que não são hold. | Fila interna da placa, HDMI, `entryToCopiedMs` do callback, fonte `File`. |
| `decode` | Campo `ms` do evento `Cpu` chamado `Decode`. | O `ms` do evento `Source`, e uma soma de estágios de GPU. |
| `enhance` | Ticks de GPU fundidos da lista de enhancement, uma vez por frame. Camada NR aninhada conta uma vez. Color tem de estar `Measured`. 0 significa Color medido e enhancement desligado. | Blit, VideoHdr, e a soma dos `gpu*P95Ms` do log. |
| `present_return` | Relógio do host, da chegada no Present real submetido até o retorno do Present. Frames gerados ficam de fora. | Scanout, vblank DXGI, fóton, latência de tela. |

`present_return stops when the application Present call returns. It is not scanout, not a DXGI vblank, and not screen or photon latency.`

Os quatro números não são fatias de um intervalo só. Não se somam. `enhance` é tempo de GPU; os outros usam o relógio do host.

`--warmup` aqui vale 2 segundos, como o analisador de frames e o diagnóstico do aplicativo. Um trace curto precisa de `--warmup 0`. O comando `measure` continua com padrão 0.

Quando o trace não tem amostra daquele estágio, o log entra no lugar, com `frame_quantiles: false`:

| Campo do log | Estágio | O que os quantis descrevem |
| --- | --- | --- |
| `capture-timing` `readAgeMs` | `capture` (`log_line`) | Uma idade publicada por linha, cerca de uma por segundo. Não é cada callback. |
| `player-timing` `decodeP95Ms` | `decode` (`log_window_p95`) | O P95 impresso já é um `TimingWindow`. A média por frame fica `null`. `printed_window` espalha esses P95. |
| `capture-decode` `decodeMs` | `decode`, só se o P95 acima não existir | Média corrida do decoder, não amostra por frame. |
| `player-timing` `enhancementProcessingMs` | `enhance` (`log_window_mean`) | Média de janela já pronta. P50/P95/P99 de frame ficam `null`. |
| `capture-timing` `callbackToPresentReturnP95Ms` | `present_return` (`log_window_p95`) | P95 impresso do callback até o retorno do Present, incluindo presents gerados no scheduler ao vivo. Não é scanout. |

`present_call` fica em `accompanying_ms`: é só o tempo dentro da chamada Present (`presentBeginHost` até `presentEndHost`, ou `presentCpuP95Ms` / `presentP95Ms` no log). `capture_callback_copy` é `entryToCopiedMs`. Nenhum dos dois substitui `capture` nem `present_return`.

No Windows, com a pasta ou o zip do diagnóstico:

```powershell
py -3 tools\measurement_harness\harness.py export-run --work-dir D:\tests\veyra-latency-before --input D:\diagnostico\VeyraDiagnostico.zip --label before
py -3 tools\measurement_harness\harness.py export-run --work-dir D:\tests\veyra-latency-after --input D:\diagnostico\depois --label after
py -3 tools\measurement_harness\harness.py compare-runs --work-dir D:\tests\veyra-latency-compare --before D:\tests\veyra-latency-before\latency-run.json --after D:\tests\veyra-latency-after\latency-run.json
```

Um zip é desempacotado em `--work-dir/diagnostic-input`, só com os nomes conhecidos (`raw/trace.csv`, `raw/veyra-log.txt`, `raw/telemetry.csv` e os mesmos arquivos na raiz). Membro com `..` ou caminho absoluto é recusado.

## Upstream e este fork na mesma máquina

O aplicativo upstream não tem o exportador de diagnóstico deste fork. A comparação dos dois usa ferramentas que não conhecem o Veyra: PresentMon, `nvidia-smi` e o tempo de CPU do processo. O script é `tools/measurement_harness/collect-compare.ps1`. Ele não muda clock, persistência nem limite de potência, e não pede UAC sozinho. Se o ETW do PresentMon recusar acesso, abra você mesmo um PowerShell elevado e rode de novo.

O painel desta comparação é 2560×1440 a 200 Hz. Um refresh é 5 ms (`1000/200`). Esse 5 ms é aritmética do valor declarado. O relatório marca `detected: false`. Não é frame time medido e não é latência de tela.

Os dois installs podem se chamar `veyra_qml_ui.exe`. O script casa o caminho completo do exe e exige um único processo. Feche o outro antes de coletar: a utilização, o clock e a VRAM do `nvidia-smi` são do adaptador inteiro.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\measurement_harness\collect-compare.ps1 `
  -App original -ExePath 'C:\Program Files\VeyraUpstream\veyra_qml_ui.exe' -WorkDir 'D:\tests\veyra-host'
powershell -NoProfile -ExecutionPolicy Bypass -File tools\measurement_harness\collect-compare.ps1 `
  -App fork -ExePath 'D:\VeyraFork\veyra_qml_ui.exe' -WorkDir 'D:\tests\veyra-host' -Compare
```

O mesmo cenário nos dois: mesma entrada da Ripsaw, o mesmo formato, a mesma janela ou o mesmo modo de tela, a imagem já em movimento, a mesma duração (`-Seconds`, padrão 60, entre 5 e 1800). `-Launch` abre o exe e não o fecha. Sem `-Launch`, o processo já tem de estar rodando. O PresentMon, se estiver no PATH ou em `-PresentMon`, grava `presentmon.csv` com `--process_id` e a sessão `VeyraHostCompare`. Este repositório não distribui o binário do PresentMon.

Cada pasta (`original/` e `fork/`) recebe:

| Arquivo | Conteúdo |
| --- | --- |
| `presentmon.csv` | CSV do PresentMon, quando o executável existe. |
| `gpu.csv` | Uma linha por segundo: `unix_s,utilization_gpu_percent,utilization_memory_percent,clock_sm_mhz,clock_mem_mhz,memory_used_mib,memory_total_mib,power_w,temperature_c`. |
| `cpu.csv` | `unix_s,pid,process_name,cpu_percent_of_one_core,working_set_mib`. 100 significa um núcleo lógico ocupado o passo inteiro. Pode passar de 100. Não é o `cpu_veyra` do `telemetry.csv`. |
| `photon-camera.csv` | Cabeçalho `trial,camera_fps,frames_from_marker_to_panel`. O script não preenche contagem e não assiste ao vídeo. O teste em câmera lenta do app (Configurações > Comparar com o original) preenche o arquivo com os testes aceitos e acrescenta colunas informativas depois dessas três (`delay_ms,method,video,press_frame,response_frame`); os leitores procuram as colunas pelo nome. Os testes rejeitados ficam só em `slowmo/slowmo.json`. |
| `collect-manifest.json` | Schema `veyra-host-collect/1`. `changed_driver_settings` fica falso. |

`compare-hosts` escreve `host-compare.json` (schema `veyra-host-compare/1`) e `host-compare.md` no `--work-dir`. O delta é o fork menos o original. Cada métrica tem `mean`, `p50`, `p95` e `p99` quando os dois lados têm amostra.

| Métrica | O que é | O que não é |
| --- | --- | --- |
| `presentmon_frame_time_ms` | `MsBetweenPresents` (ou `msBetweenPresents` no CSV 1.x): intervalo entre chamadas Present. | O refresh de 5 ms, scanout, latência de tela. |
| `presentmon_present_api_ms` | Tempo dentro da chamada Present (`MsInPresentAPI`). | Scanout, latência de tela. |
| `presentmon_until_displayed_ms` | `MsUntilDisplayed`, quando a célula é número. `NA` sai da conta. Estimativa do sistema de quando o quadro foi mostrado. | Fotodetector, contagem de celular, `present_return` do Veyra. |
| `presentmon_click_to_photon_ms` | `MsClickToPhotonLatency`: do clique de mouse que o PresentMon associou ao quadro até o tempo de display dele. | Contagem de câmera lenta, fotodetector de laboratório. |
| `phone_camera_click_to_photon_ms` | `frames_from_marker_to_panel / camera_fps * 1000`, do aperto até a primeira mudança na tela, contado pelo teste em câmera lenta do app ou à mão. | `MsUntilDisplayed`, `present_return`. O erro de um quadro da câmera (4,2 ms a 240 fps) fica dentro do número. |
| `gpu_utilization_percent`, clocks, `gpu_memory_used_mib`, potência e temperatura | Amostra do adaptador, consulta somente. | Tempo de estágio D3D12, VRAM só do processo. |
| `process_cpu_percent_of_one_core` | Delta de tempo de CPU do processo sobre o passo de parede. | `cpu_veyra` do amostrador do produto. |
| `present_mode` | Contagem do `PresentMode`. Diz como o quadro foi entregue ao desktop. | Milissegundos, e não diz se um fóton saiu do painel. |

Os estágios `capture`, `decode`, `enhance` e `present_return` continuam só no fork. `compare-hosts` lê `latency-run.json` dentro da pasta do fork, ou `--fork-latency`. O lado original fica `available: false`: o upstream não tem exportador, e o PresentMon não reconstrói esses estágios. Um `latency-run.json` deixado na pasta original é ignorado.

Celular, opcional: filme no mesmo quadro o marcador do clique (LED do teclado, dedo, ou um flash) e a prévia. Conte os quadros da câmera até a primeira mudança no painel. Escreva o fps real da câmera, não assuma 240. Em 2560×1440 a 200 Hz o painel anda de 5 em 5 ms; a câmera não está travada nesse relógio.

Os testes deste diretório rodam em Linux com CSV sintético. Eles não medem a RTX 4060 Ti, a Ripsaw, o PS5 nem o painel de 200 Hz, e não produzem uma latência medida.
