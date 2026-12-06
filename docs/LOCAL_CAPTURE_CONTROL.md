# Native recording and screenshot control

Turn it on in **Settings → Playback → Allow local control of recording and screenshots**, then click **Copy connection information**. Combine the address and `Authorization: Bearer …` Request headers are populated into native tools. The feature is turned off each time it is started, and new credentials are generated each time it is turned on. Turning off the feature immediately invalidates credentials and leaves ongoing recordings for the software to manually stop.

The address defaults to `http://127.0.0.1:18765/control/`. Use the native HTTP client and bring the copied `Authorization` Request header. Write operations use an empty request body, which can also be used `Content-Type: application/json` send `{}`. 

| method | path | action |
|---|---|---|
| `GET` | `/control/state` | View recording, screenshots and instant replay status |
| `POST` | `/control/screenshot` | Save the current screen according to the existing screenshot settings |
| `POST` | `/control/record/start` | Start recording according to existing recording settings |
| `POST` | `/control/record/stop` | Stop recording and let the recorder finish |
| `POST` | `/control/replay/save` | To write to the existing instant playback buffer, instant playback needs to be enabled in the software first. |

`202 accepted` Indicates that the software accepts the action and the file is still written asynchronously by the recorder or screenshot processing. Repeating start or stop returns `200 unchanged`. Status interface returns `recording`, `recordingFailed`, `replayEnabled`, `replaySaving`, `screenshotBusy` and `screenshotSaved`, both are Boolean values.`409` Indicates that it is currently busy or the operation is unavailable.`429` Indicates that the request is too fast. The interval between read requests is at least 250 milliseconds and the interval between write requests is at least 300 milliseconds.

The interface follows the native recording control entry proposed by Arucious. [PR #356](https://github.com/Likely7/Veyra-NRVideo/pull/356)
