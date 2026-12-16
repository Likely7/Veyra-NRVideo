# 指纹库增量更新

统一调用和发布协议见 [数据更新接口 v1](DATA_UPDATES.md)。

字幕译文使用 [字幕更新](SUBTITLE_UPDATES.md)。当更新新增、删除或替换音轨时，使用指纹库增量包；随指纹版本绑定的内置字幕一并更新。用户在 `languages/` 装的其他字幕包不会被覆盖，仍按音频修订号判断是否兼容。

## 使用

新版便携播放器在「设置 → 游戏字幕增强 → 检查字幕更新」同时检查指纹库。对有精确基线的资源，显示所需下载量；点击「安排指纹库更新」，可立即「重启完成更新」或留待下次从根目录的 `Veyra.exe` 启动。启动器在打开播放器前下载、校验并安装已确认的增量。没有匹配的增量时，如果签名公告提供完整库地址，可点「查看完整库」。需要新音频修订的译文在指纹库安装后重新检查。

下面的独立安装方式仍适用于手动下载的包。

先让 Veyra 完成现有库的首次准备，然后退出 Veyra 和独立字幕程序。官方便携包的更新器解压后可直接双击 `Apply.cmd`，输入原来 `Veyra.exe` 所在目录。也可以在带本更新模块的版本中运行以下命令：

```powershell
$root = 'D:\Veyra\GameSub'
& "$root\runtime\python.exe" -m gamesub update-recognition --install-root $root `
  --package 'D:\Downloads\recognition-delta.zip' --sha256 '<公布的 SHA-256>'
```

若新版库有提供增量资产的签名组件公告，使用「检查字幕更新」刷新现有公告缓存，然后退出软件。将上面命令的 `--package` / `--sha256` 换成 `--offer 'D:\Veyra\GameSub\.updates\offer.json' --resource police_unified`，工具会核对签名、选择精确匹配的基线并下载。界面里的资源公告继续打开发布方的更新说明；没有公告也能用本地 ZIP。

更新器先在临时目录重建并校验新版，再原地替换指纹资源并切换清单。成功后删除备份；不会保留可撤回的旧版本目录。中途退出时，下次从根目录的 `Veyra.exe` 启动会先完成恢复。对于手动包，也可以重新运行 `Apply.cmd` 恢复后重试。更新仍需空间暂存新版；失败时恢复原库，没有精确匹配的增量时安装对应完整库。

## 生成与验收

```powershell
python scripts/gamesub/package_resource_delta.py --base old/GameSub/resources.json `
  --target new/GameSub/resources.json --resource police_unified --output police-delta.zip
python scripts/gamesub/package_resource_installer.py --delta police-delta.zip `
  --output police-update-win64.zip --readme update-instructions.txt
```

输入是两份**已经展开**的完整资源清单。生成器按资源字段配对文件，因此安装路径可以是旧版平铺、`recognition/` 或版本目录；基线仍以文件内容和修订号精确匹配。SQLite、按轨索引和复核模板传输相同偏移下发生变化的块，文件增删和长度变化也由新版清单定义。具有按轨索引的库使用首次准备流程的 `rebuild_candidate()` 重建候选倒排，无需下载候选数组；其它紧凑库仍可按文件块差量更新，下载体积取决于文件改动范围。追捕结束声音识别库（`police_reset_audio`）的新增、替换和删除也会随清单更新。增量目标的 compact 索引必须用内容哈希或资源修订号绑定；如果目标仍按文件修改时间绑定，先重新构建索引再打包。改变识别后端或没有支持的资源布局时，分发完整库。

发布前，用实际基线验证安装、安装中断恢复和识别回放；安装器校验目标文件的 SHA-256 后才替换原文件。可用生成器输出的 `resource`、`base`、`target`、`filename`、`bytes`、`sha256`，加 HTTPS 的 `url` 后放入现有组件签名公告的 `database.resource_deltas`；`database.revisions` 需列出目标修订。公告的 `database.url` 可指向本地安装包的说明或完整库。首次安装继续使用原有紧凑资源包。
