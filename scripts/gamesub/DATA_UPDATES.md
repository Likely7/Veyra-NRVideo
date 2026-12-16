# LocalizationPlus 数据更新接口 v1

字幕译文和音频指纹更新共用 `gamesub.data_updates`。它接收**实际启用的识别清单**，并按资源返回版本、下载方案和结果。完整安装仍走原来的紧凑资源准备流程；更新插件程序本身仍使用现有组件更新器。

## 调用端

```powershell
$gs = 'D:\Veyra\GameSub'
& "$gs\runtime\python.exe" -m gamesub.data_updates check --kind recognition `
  --resources "$gs\resources.json" --install-root $gs --resource police_unified
```

- `check` 只读，可以省略 `--resource` 查询所有适用的库。识别库默认读取 `<install-root>/.updates/offer.json`（组件更新检查缓存的签名公告），也可通过 `--offer` 指定。字幕查询改用 `--kind subtitles --locale zh-Hans`，可用 `--index` 指定已有的字幕发布索引。
- `install` 使用相同参数。单库安装可传入检查返回的 `--selection`；安装前重新计算，若基线、目标或下载项变更则拒绝应用旧选择。识别库安装必须指定一个资源 ID。对多资源字幕更新，每个资源独立提交。
- 指纹更新成功后删除旧文件；失败或中断时从临时备份恢复。字幕补丁失败时回滚 SQLite 事务，再尝试已发布的同目标完整字幕库；字幕没有面向用户的成功安装后撤回接口。字幕修复可以显式使用 `--force-full`。

新版便携设置页用 `check-online --kind recognition` 刷新签名指纹公告，用 `queue --kind recognition --pick <id> <selection>` 安排用户确认的增量（可重复 `--pick`）。队列只保存已确认的选择，不修改资源。持有安装锁的启动器在播放器打开前调用 `apply-pending`，逐库复核选择、下载并安装；某库失败时继续使用该库原来的版本。此流程要求正在使用便携版根目录中的 `GameSub/resources.json`。

标准输出是一条 JSON，顶层包含 `api: 1`、`kind`、`status`，以及成功查询时的 `resources`（以资源 ID 索引）。`activation` 告诉宿主何时允许应用：字幕是 `worker-paused`，识别库是 `player-closed`。旧播放器字幕入口会调用同一实现，原有设置页无需更换。

| 资源状态 `mode` | 调用方含义 |
| --- | --- |
| `available` | 有匹配方案。读取 `from_revision`、`revision`、`method`、`bytes` 和 `selection`。 |
| `current` / `newer` | 当前无需下载。`newer` 只用于可比较版本序号的字幕库。 |
| `missing-audio` / `incompatible-audio` | 当前没有匹配的识别库；应先解决识别资源，再检查字幕。 |
| `full-required` | 没有针对当前识别基线的差量。若公告有地址，返回 `full_url`，交由用户安装现有完整库。 |
| `patch` / `baseline` | 应用的方式和最终活跃修订。 |
| `failed` / `different-tier` / `unpublished` | 此资源未应用；字幕错误可附带 `detail`。顶层 `status: error` 表示本次请求不能执行。 |

## 发布端

字幕继续使用 GTAVI-LocalizationPlus-Translations 的索引协议。按音频修订和字幕结构选择补丁链，只有比同目标完整字幕库更小才采用补丁。

指纹差量由 [指纹库生成工具](RECOGNITION_UPDATES.md) 从两个完整版本产生。把生成器的资产记录加上 HTTPS `url`，写入现有签名组件公告：

```text
database.generation           : 正整数公告版本（用于提示）
database.resource_update_api  : 1
database.revisions            : { "<资源 ID>": "<目标识别修订>" }
database.resource_deltas      : [{ resource, base, target, filename, bytes, sha256, url }]
database.url                  : 可选，完整库或其安装说明的 HTTPS 地址
```

同一目标可发布多条来自不同基线的差量，每个资源和基线最多一条。识别修订号不可排序；只针对精确基线选到目标的一跳，不在安装过程中逐个启用中间版。其它库的版本不影响该资源的匹配。已有 `supersedes` 全库公告继续支持，签名生成器在签名前检查新增字段。

## 写入与恢复

`update_workflow` 负责下载方案、选择标记和更新锁，`update_assets` 负责 HTTPS、大小和 SHA-256。字幕和指纹写入以**识别清单所在目录**共享同一把锁；运行组件与数据放在不同目录时，也按当前真正读取的清单协调。每次写入前，字幕重新核对当前音频修订。

字幕应用器以 SQLite 事务提交译文或切换经验证的完整字幕文件。指纹应用器先在版本目录恢复按轨数据、元数据、滤镜模板和内置字幕，再复用 `prepare_resources.rebuild_candidate()`。目标文件通过 SHA-256 校验后替换原文件，再原子切换清单。完成后删除临时备份，识别引擎始终读一份完整索引。
