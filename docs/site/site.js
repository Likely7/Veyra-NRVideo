(function(){
  var root=document.documentElement;
  var btn=document.getElementById('theme-btn');
  function cur(){return root.getAttribute('data-theme')||'dark'}
  function label(){if(btn){var t=cur();btn.setAttribute('aria-label','Switch to '+(t==='dark'?'light':'dark')+' theme');btn.setAttribute('aria-pressed',t==='light'?'true':'false')}}
  label();
  if(btn)btn.addEventListener('click',function(){var t=cur()==='dark'?'light':'dark';root.setAttribute('data-theme',t);try{localStorage.setItem('vy-theme',t)}catch(e){}label()});
  var mb=document.getElementById('menu-btn'),links=document.getElementById('site-links');
  if(mb&&links)mb.addEventListener('click',function(){var o=links.classList.toggle('open');mb.setAttribute('aria-expanded',o?'true':'false')});
  // Live numbers from the public GitHub API (optional; build-time values stay if it fails).
  var live=document.querySelectorAll('[data-live]');
  if(!live.length)return;
  var repo='CodyKoInABox/Veyra-CodyKoInABox';
  function set(k,v){document.querySelectorAll('[data-live="'+k+'"]').forEach(function(el){el.textContent=v})}
  fetch('https://api.github.com/repos/'+repo,{headers:{Accept:'application/vnd.github+json'}}).then(function(r){if(!r.ok)throw 0;return r.json()}).then(function(d){
    set('stars',d.stargazers_count.toLocaleString('en-US'));set('forks',d.forks_count.toLocaleString('en-US'));
    set('pushed',new Date(d.pushed_at).toLocaleString('en-US',{dateStyle:'medium',timeStyle:'short'}));
    document.querySelectorAll('.live').forEach(function(el){el.dataset.state='ok';el.textContent='Live from the GitHub API'});
  }).catch(function(){});
  fetch('https://api.github.com/repos/'+repo+'/pulls?state=open&per_page=100').then(function(r){if(!r.ok)throw 0;return r.json()}).then(function(a){set('openprs',String(a.length))}).catch(function(){});
})();
