const P=[
  ['Status',pStatus,'status'],['Quick Setup',pQuick,'quick'],['LAN / DHCP',pNetwork,'network'],
  ['NAT & Firewall',pFirewall,'firewall'],['Wireless',pWireless,'wireless'],['Site Survey',pSurvey,'survey'],
  ['Routing & QoS',pRouting,'routing'],['Diagnostics',pDiag,'diagnostics'],['Packages',pPackages,'packages'],['System',pSystem,'system']
];
function tabFromHash(){const h=(location.hash||'').replace(/^#/,'').toLowerCase(),idx=P.findIndex(x=>x[2]===h);return idx>=0?idx:0;}
T=tabFromHash();
$('nv').innerHTML=P.map((m,i)=>`<a href="#${m[2]}" data-i="${i}"${i===T?' class="on"':''}>${m[0]}</a>`).join('');
$('nv').onclick=e=>{const a=e.target.closest('a');if(!a)return;e.preventDefault();setTab(+a.dataset.i);};
function isBusyEdit(){const ae=document.activeElement;if(ae&&$('mn')?.contains(ae)&&/INPUT|TEXTAREA|SELECT/.test(ae.tagName))return true;const det=$('mn')?.querySelector('details');return Boolean(det&&det.open);}
function setTab(idx){
  T=(idx>=0&&idx<P.length)?idx:0;
  S.dirty=false;
  const tab=P[T][2];
  if(location.hash!=='#'+tab)history.replaceState(null,'','#'+tab);
  [...$('nv').children].forEach((x,i)=>x.classList.toggle('on',i===T));
  ren();
  refreshAll(true).then(()=>{
    if(P[T][2]===tab){
      if(!S.dirty&&!isBusyEdit())ren();
      if(tab==='diagnostics'&&S.logOut.indexOf('Click Refresh')===0)loadSysLog();
      if(tab==='packages'&&!S.pkg)loadPkgs();
    }
  });
}
['input','change'].forEach(ev=>$('mn').addEventListener(ev,e=>{
  const t=e.target;
  if(!t||!/INPUT|TEXTAREA|SELECT/.test(t.tagName))return;
  if(['dgtool','logtype','wmmac','tzsel','acl_pick','pkgq','pkgf'].includes(t.id))return;
  S.dirty=true;
}));
window.addEventListener('hashchange',()=>setTab(tabFromHash()));
['mousemove','keydown','click','touchstart'].forEach(ev=>document.addEventListener(ev,()=>{lastAct=Date.now();authPaused=false;},{passive:true}));
function ren(){
  updateHeader();$('mn').innerHTML=P[T][1]();const tab=P[T][2];
  if(tab==='quick')togQuick();
  if(tab==='network'){const rt=(S.ex&&S.ex.router)||{},isNat=(rt.mode==='router'||rt.mode==='wisp');togNet(isNat?'1':(S.cf.ip_config_method||'1'));}
  if(tab==='firewall')togFw();
  if(tab==='wireless'){fillChannels();togSec();}
  if(tab==='routing')togDdns();
}
document.cookie='ui=modern; path=/';
refreshAll(true).then(()=>{ren();if(P[T][2]==='diagnostics'&&S.logOut.indexOf('Click Refresh')===0)loadSysLog();if(P[T][2]==='packages'&&!S.pkg)loadPkgs();});
setInterval(()=>{S.upSec++;const e=$('ut');if(e)e.textContent=ut(S.upSec);},1000);
setInterval(async()=>{
  if(pollBusy||!$('md').hidden||authPaused)return;
  const toSec=Number(S.cf.auth_timeout)||0;
  if(toSec>0&&(Date.now()-lastAct)>=toSec*1000)return;
  pollBusy=true;pollTick++;
  const tab=P[T][2];
  try{
    if(tab==='status'){await refreshAll(true);if(P[T][2]==='status')ren();}
    else if(pollTick%2===0&&!isBusyEdit()&&!S.dirty&&['system','firewall','routing','network','wireless'].includes(tab)){
      await refreshAll(true);
      if(P[T][2]===tab&&!isBusyEdit()&&!S.dirty)ren();
    }else{
      await getJ('/api/status.json').then(d=>{S.st=d;S.upSec=Number(d.uptime_sec)||S.upSec;updateHeader();}).catch(e=>{if(String(e.message)==='HTTP 401')authPaused=true;});
    }
  }finally{pollBusy=false;}
},6000);
