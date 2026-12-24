const endpoint = 'http://127.0.0.1:18765';
const address = document.getElementById('url');
const badge = document.getElementById('badge');
const button = document.getElementById('go');
const status = document.getElementById('status');

function showStatus(message, ok) {
  status.textContent = message;
  status.className = ok ? 'ok' : 'err';
}

function httpAddress(value) {
  if (!value) return '';
  try {
    const url = new URL(value);
    if ((url.protocol === 'http:' || url.protocol === 'https:') && !url.username && !url.password) {
      url.hash = '';
      return url.href;
    }
  } catch {
    return '';
  }
  return '';
}

function detectPlatform(rawUrl) {
  const clean = httpAddress(rawUrl);
  if (!clean) return null;
  let url;
  try {
    url = new URL(clean);
  } catch {
    return null;
  }
  const host = url.hostname.toLowerCase();
  const path = url.pathname;
  if (host === 'b23.tv') return { label: 'B站短链', url: clean };
  if (host === 'live.bilibili.com' && /^\/(?:blanc\/|h5\/)?\d+/.test(path))
    return { label: 'B站直播', url: clean };
  if ((host === 'www.bilibili.com' || host === 'bilibili.com' || host === 'm.bilibili.com')) {
    if (/^\/video\/(?:BV[0-9A-Za-z]+|av\d+)/i.test(path)) return { label: 'B站视频', url: clean };
    if (/^\/bangumi\/play\/(?:ep|ss)\d+/i.test(path)) return { label: 'B站番剧', url: clean };
  }
  if (host === 'youtu.be' && path.length > 1) return { label: 'YouTube', url: clean };
  if (host === 'www.youtube.com' || host === 'youtube.com' || host === 'm.youtube.com') {
    if ((path === '/watch' && url.searchParams.has('v')) ||
        /^\/(?:live|shorts|embed)\/[^/]+/.test(path)) {
      return { label: 'YouTube', url: clean };
    }
  }
  if (host === 'clips.twitch.tv' && path.length > 1) return { label: 'Twitch 剪辑', url: clean };
  if (host === 'www.twitch.tv' || host === 'twitch.tv' || host === 'm.twitch.tv') {
    if (/^\/videos\/\d+/.test(path)) return { label: 'Twitch 点播', url: clean };
    if (/^\/[^/]+\/clip\/[^/]+/.test(path)) return { label: 'Twitch 剪辑', url: clean };
    const m = /^\/([a-zA-Z0-9_]{2,32})\/?$/.exec(path);
    const reserved = new Set(['directory', 'downloads', 'jobs', 'p', 'settings', 'subscriptions', 'inventory', 'wallet', 'search', 'videos']);
    if (m && !reserved.has(m[1].toLowerCase())) return { label: 'Twitch 直播', url: clean };
  }
  return null;
}

async function getTarget() {
  const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
  const tabUrl = httpAddress(tab?.url);
  // Supported online platforms use MSE/blob video elements; send the canonical page URL directly.
  const platform = detectPlatform(tabUrl);
  if (platform) return platform;

  if (tab?.id != null) {
    try {
      const [{ result }] = await chrome.scripting.executeScript({
        target: { tabId: tab.id },
        func: () => {
          const videos = [...document.querySelectorAll('video')];
          const direct = videos.filter(video => /^https?:\/\//i.test(video.currentSrc));
          return (direct.find(video => !video.paused) || direct[0])?.currentSrc;
        }
      });
      if (httpAddress(result)) return { label: '直接视频流', url: httpAddress(result) };
    } catch {
      // Some tabs allow reading tab.url without script injection.
    }
  }
  return tabUrl ? { label: '', url: tabUrl } : { label: '', url: '' };
}

let selectedUrl = '';
getTarget().then(target => {
  selectedUrl = target.url;
  address.textContent = target.url;
  if (target.label) {
    badge.textContent = target.label;
    badge.classList.add('show');
  }
  button.disabled = !selectedUrl;
  if (!selectedUrl) showStatus('当前标签页没有可用的 HTTP 或 HTTPS 地址', false);
}).catch(() => showStatus('无法读取当前标签页', false));

button.addEventListener('click', async () => {
  if (!selectedUrl) return;
  button.disabled = true;
  showStatus('正在连接 Veyra…', true);
  try {
    const running = await fetch(endpoint + '/ping', {
      cache: 'no-store',
      signal: AbortSignal.timeout(2000)
    }).then(response => response.ok, () => false);
    if (!running) {
      showStatus('正在通过协议启动 Veyra…', true);
      window.location.href = 'veyra://play?url=' + encodeURIComponent(selectedUrl);
      return;
    }
    const response = await fetch(endpoint + '/play', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ url: selectedUrl }),
      signal: AbortSignal.timeout(5000)
    });
    if (!response.ok) throw new Error('Veyra 拒绝了播放请求');
    showStatus('已发送到 Veyra 播放', true);
  } catch (error) {
    showStatus(error.message || '发送地址失败', false);
    button.disabled = false;
  }
});
