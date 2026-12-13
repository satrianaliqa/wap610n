function pDiag(){
  const needTarget=(S.dgTool==='ping'||S.dgTool==='trace');
  return `<div class="p"><h2>Network &amp; RF Diagnostics</h2><form onsubmit="runDiag(event)"><div class="r">
    <select id="dgtool" style="max-width:190px" onchange="S.dgTool=this.value;ren()">${opt([['ping','Ping (3x ICMP)'],['trace','Traceroute'],['arp','ARP Table'],['route','Routing Table'],['ps','Top Processes'],['wlan_stats','Wi-Fi RF Debug Stats'],['tc_stats','Bridge / VLAN / tc'],['nat_stats','NAT / Firewall & Conntrack']],S.dgTool)}</select>
    ${needTarget?`<input id="dghost" value="${esc(S.dgHost)}" maxlength="64" placeholder="Host or IPv4" required>`:''}
    <button class="t p" id="dgbtn">Run</button>
  </div><pre id="dgout">${esc(S.dgOut)}</pre></form></div>
  <div class="p"><h2>System Log<div class="r"><select id="logtype" style="width:auto" onchange="S.logType=this.value;loadSysLog()">${opt([['dmesg','Kernel (dmesg)'],['syslog','Syslog (logread)']],S.logType)}</select><button class="t s" onclick="loadSysLog()">Refresh</button></div></h2><pre id="dmout">${esc(S.logOut)}</pre></div>`;
}
async function runDiag(e){
  e.preventDefault();
  const btn=$('dgbtn'),tool=S.dgTool,host=$('dghost')?$('dghost').value.trim():'';
  if($('dghost'))S.dgHost=host;
  btn.disabled=true;btn.textContent='Running...';$('dgout').textContent=`Running ${tool}${host?' '+host:''}...`;
  try{S.dgOut=(await postForm('/cgi-bin/diagnostics.cgi',{tool,target:host}))||'(no output)';}
  catch(err){S.dgOut='Error: '+err.message;}
  if($('dgout'))$('dgout').textContent=S.dgOut;if($('dgbtn')){$('dgbtn').disabled=false;$('dgbtn').textContent='Run';}
}
async function loadSysLog(){
  if($('dmout'))$('dmout').textContent='Loading '+S.logType+'...';
  try{S.logOut=(await getT('/cgi-bin/diagnostics.cgi?tool='+encodeURIComponent(S.logType)+'&_t='+Date.now()))||'(empty)';}
  catch(err){S.logOut='Error: '+err.message;}
  if($('dmout'))$('dmout').textContent=S.logOut;
}

function pSystem(){
  const cf=S.cf,rm=S.rm,ex=S.ex,op=ex.opmode||{},wd=ex.watchdog||{},sys=ex.system||{};
  const sju=rm.sshj_user||'',sjd=rm.sshj_host||'wap610n';
  const sjState=rm.sshj_running?'<span class="u">Tunnel: Connected</span>':(rm.sshj_watchdog?'<span class="u w">Tunnel: Connecting</span>':'<span class="u w">Tunnel: Stopped</span>');
  const rmBadges=`<span class="u${rm.ssh?'':' w'}">SSH:${rm.ssh?'Listening :22':'Stopped'}</span> <span class="u${rm.telnet?'':' w'}">Tel:${rm.telnet?'Listening :23':'Stopped'}</span> ${sjState}`;
  const tzOpts=[['UTC0','UTC (UTC0)'],['WIB-7','WIB Jakarta (UTC+7)'],['WITA-8','WITA (UTC+8)'],['WIT-9','WIT (UTC+9)'],['SGT-8','SGT/HKT (UTC+8)'],['JST-9','JST Tokyo (UTC+9)'],['EST5EDT,M3.2.0,M11.1.0','US Eastern'],['CET-1CEST,M3.5.0,M10.5.0/3','Central Europe']];
  if(sys.tz&&!tzOpts.some(x=>x[0]===sys.tz))tzOpts.push([sys.tz,'Custom ('+sys.tz+')']);
  const jPct=Number(sys.jffs_pct)||0;
  const jBadge=sys.flash_save_err?`<span class="u e">Flash Error: ${esc(sys.flash_save_err)}</span>`:(sys.jffs_total_kb?`<span class="u${jPct>=85?' w':''}">ConfigFS: ${sys.jffs_used_kb}/${sys.jffs_total_kb} KB (${jPct}%)</span>`:'');
  return `<div class="p"><h2>Administration &amp; Access</h2><form onsubmit="saveAdmin(event)"><div class="f">
    <label>New Password</label><input type="password" name="p1" maxlength="64" placeholder="Leave blank to keep current">
    <label>Confirm Password</label><input type="password" name="p2" maxlength="64" placeholder="Re-enter new password">
    <label>Idle Timeout (s)</label><input type="number" name="timeOut" min="60" max="3600" value="${esc(cf.auth_timeout||'600')}" required>
    <label>Wireless UI Access</label><label class="c"><input type="checkbox" name="wirelessMgmt"${cf.wireless_mgmt!=='0'?' checked':''}>Allow management over Wi-Fi</label>
  </div><div class="z"><button class="t p">Save Admin Settings</button></div></form></div>

  <div class="p"><h2>Remote Services &amp; SSH-J Tunnel<span>${rmBadges}</span></h2><form onsubmit="saveRemote(event)"><div class="f">
    <label>Daemons</label><div class="r"><label class="c"><input type="checkbox" id="rssh"${rm.ssh?' checked':''}>SSH (22)</label><label class="c"><input type="checkbox" id="rtel"${rm.telnet?' checked':''}>Telnet (23)</label><label class="c"><input type="checkbox" id="rupnp"${rm.upnp?' checked':''}>UPnP</label><label class="c"><input type="checkbox" id="rsj"${rm.sshj?' checked':''}>SSH-J Tunnel</label></div>
    <label>SSH-J User / Host</label><div class="r"><input id="rsju" maxlength="48" placeholder="username" value="${esc(sju)}" oninput="updSjCmd()"><input id="rsjd" maxlength="32" placeholder="wap610n" value="${esc(sjd)}" oninput="updSjCmd()"></div>
    <label>SSH-J Command</label><div class="r"><code id="sjcmd">ssh -J ${esc(sju||'<username>')}@ssh-j.com root@${esc(sjd)}</code><button type="button" class="t s" onclick="copyTxt($('sjcmd').textContent)">Copy</button></div>
  </div><div class="z"><button class="t p">Save Remote Access</button></div></form></div>

  <div class="p"><h2>Clock, Timezone &amp; Hardware Guards</h2><div class="f">
    <label>Device Clock</label><div class="r"><code id="sysnow">${esc(sys.now||'-')}</code><button type="button" class="t s" onclick="doTimeSync()">Sync HTTP Date</button></div>
    <label>Timezone (TZ)</label><div class="r"><select id="tzsel" onchange="if(this.value)$('tztxt').value=this.value">${opt(tzOpts,sys.tz||'UTC0')}</select><input id="tztxt" maxlength="32" value="${esc(sys.tz||'UTC0')}" placeholder="POSIX TZ"><button type="button" class="t p s" onclick="saveTz()">Save TZ</button></div>
    <label>LED Night Mode</label><div class="r"><label class="c"><input type="checkbox" id="ledn"${sys.led_night==='1'?' checked':''} onchange="saveLed()">Turn off front LEDs (stealth)</label></div>
    <label>Loop Breaking</label><div class="r"><label class="c"><input type="checkbox" id="loopb"${op.loop_breaking==='1'?' checked':''} onchange="saveLoop()">Enable STP-like Station loop guard</label></div>
  </div></div>

  <div class="p"><h2>Ping Watchdog<span class="u${wd.running?'':' w'}">${wd.running?'Running':'Stopped'}</span></h2><form onsubmit="saveWatchdog(event)"><div class="f">
    <label>Watchdog</label><label class="c"><input type="checkbox" name="enabled"${wd.enabled==='1'?' checked':''}>Auto-recover or reboot after consecutive ping loss</label>
    <label>Target IP / Host</label><input name="target" value="${esc(wd.target||'1.1.1.1')}" required>
    <label>Interval / Retries</label><div class="r"><input name="interval" type="number" min="30" max="3600" value="${esc(wd.interval||'60')}"><input name="max_fail" type="number" min="2" max="20" value="${esc(wd.max_fail||'5')}"></div>
    <label>Failure Action</label><select name="action_mode">${opt([['recover','Recover Wi-Fi & DHCP (Recommended)'],['reboot','Reboot Device (uptime >= 180s)']],wd.action||'recover')}</select>
  </div>${wd.log?`<pre>${esc(wd.log)}</pre>`:''}<div class="z"><button class="t p">Save Watchdog</button></div></form></div>

  <div class="p"><details><summary>Power Tools: SSH Keys &amp; Startup Script (rc.local)</summary>
    <form style="margin-top:8px" onsubmit="saveSshKeys(event)"><div class="f"><label>authorized_keys</label><textarea id="sshkeys" class="m" placeholder="ssh-ed25519 AAAA...">${esc(sys.ssh_keys||'')}</textarea></div><div class="z"><button class="t p">Save SSH Keys</button></div></form>
    <form style="margin-top:8px" onsubmit="saveRcLocal(event)"><div class="f"><label>/mnt/jffs2/rc.local</label><textarea id="rclocal" class="m" placeholder="#!/bin/sh">${esc(sys.rc_local||'')}</textarea></div><div class="z"><button class="t p">Save Startup Script</button></div></form>
  </details></div>

  <div class="p"><h2>Backup, NOR Flash &amp; Firmware${jBadge}</h2><div class="f">
    <label>Config Backup</label><div class="r"><button type="button" class="t" onclick="dlConfig()">Download .conf</button><button type="button" class="t" onclick="location.href='/cgi-bin/backup_cfg.cgi'">Full (.tar.gz)</button><input type="file" id="cfgf" accept=".conf,.cfg,.bin"><button type="button" class="t" onclick="restoreCfg()">Restore .conf</button></div>
    <label>NOR Flash Dump</label><div class="r"><button type="button" class="t" onclick="location.href='/goform/dumpFirmware?type=full'">Full 4MB</button><button type="button" class="t" onclick="location.href='/goform/dumpFirmware?type=kernel'">Kernel+RootFS (3.6M)</button><button type="button" class="t" onclick="location.href='/goform/dumpFirmware?type=config'">Cfg (128K)</button></div>
    <label>Firmware Upgrade</label><div class="r"><input type="file" id="fwf"><button type="button" class="t p" onclick="flashFw()">Flash</button></div>
    <label>Maintenance</label><div class="r"><button type="button" class="t d" onclick="doFactory()">Factory Defaults</button><a class="t" href="/network/ap_network.asp?classic=1">Classic UI</a></div>
  </div></div>`;
}

async function copyTxt(s){
  try{if(navigator.clipboard&&navigator.clipboard.writeText){await navigator.clipboard.writeText(s);msg('Copied');return;}}catch{}
  try{const t=document.createElement('textarea');t.value=s;t.style.position='fixed';t.style.opacity='0';document.body.appendChild(t);t.select();const ok=document.execCommand('copy');t.remove();if(ok){msg('Copied');return;}}catch{}
  msg('Copy failed');
}
function updSjCmd(){const u=($('rsju')?.value||'').trim()||'<username>',d=($('rsjd')?.value||'').trim()||'wap610n';if($('sjcmd'))$('sjcmd').textContent=`ssh -J ${u}@ssh-j.com root@${d}`;}
function saveAdmin(e){
  e.preventDefault();const f=e.target,p1=f.p1.value,p2=f.p2.value,to=Number(f.timeOut.value);
  if(p1!==p2)return msg('Passwords do not match');if(p1.length>64)return msg('Password max 64 chars');if(p1&&/[:\r\n\x00-\x1f\x7f]/.test(p1))return msg('Password cannot contain ":" or control characters');if(isNaN(to)||to<60||to>3600)return msg('Timeout 60-3600s');
  const params={rebootTag:'false',timeOut:String(to),wirelessMgmt:f.wirelessMgmt.checked?'1':'0'};if(p1)params.submit_admPassword=p1;
  applyGoForm('/goform/management',params,'Applying Admin Settings',12);
}
async function saveRemote(e){
  e.preventDefault();
  const ssh=$('rssh').checked?'1':'0',tel=$('rtel').checked?'1':'0',upnp=$('rupnp').checked?'1':'0',sshj=$('rsj').checked?'1':'0';
  const sju=$('rsju').value.trim(),sjd=$('rsjd').value.trim()||'wap610n';
  if(sshj==='1'&&!sju)return msg('SSH-J username required');if(sju&&!isIdent(sju))return msg('Invalid SSH-J username');if(!isIdent(sjd))return msg('Invalid device name');if(sshj==='1'&&ssh==='0')return msg('Enable SSH for SSH-J');
  try{
    msg('Applying remote services...');
    const txt=await postForm('/cgi-bin/remote_access.cgi',{ssh,telnet:tel,upnp,sshj,sshj_user:sju,sshj_host:sjd});
    let j;try{j=JSON.parse(txt);}catch{throw new Error(txt||'Invalid JSON response');}
    if(j.status==='success'){S.dirty=false;S.rm=j;ren();msg('Remote services updated');setTimeout(()=>getJ('/api/state.json').then(d=>{if(d&&d.remote){S.rm=d.remote;if(P[T][2]==='system'&&!isBusyEdit()&&!S.dirty)ren();}}).catch(()=>{}),2500);}
    else{msg(j.message||'Failed');}
  }catch(err){msg('Remote access error: '+err.message);}
}
async function doTimeSync(){
  try{msg('Syncing clock via HTTP Date...');const j=await postCtl({action:'timesync'});if($('sysnow'))$('sysnow').textContent=j.now||'-';msg(j.synced?'Clock synchronized':'Offline: using fallback clock');await refreshAll(false);}
  catch(err){msg(err.message);}
}
async function saveTz(){
  try{const j=await postCtl({action:'tz',tz:$('tztxt').value.trim()});if($('sysnow'))$('sysnow').textContent=j.now||'-';S.dirty=false;await refreshAll(false);msg('Timezone saved');}
  catch(err){msg(err.message);}
}
async function saveLed(){
  const cb=$('ledn');
  try{await postCtl({action:'led',night:cb.checked?'1':'0'});S.dirty=false;await refreshAll(false);msg('LED mode updated');}
  catch(err){if(cb)cb.checked=!cb.checked;msg(err.message);}
}
async function saveLoop(){
  const op=(S.ex&&S.ex.opmode)||{},cb=$('loopb');
  try{await postCtl({action:'opmode',network_type:op.network_type||'2',bridge_mode:op.bridge_mode||'4',mac_cloning_addr:op.mac_cloning_addr||'0',loop_breaking:cb.checked?'1':'0',reboot:'0'});S.dirty=false;await refreshAll(false);msg('Loop breaking saved');}
  catch(err){if(cb)cb.checked=!cb.checked;msg(err.message);}
}
async function saveWatchdog(e){
  e.preventDefault();const f=e.target;
  try{await postCtl({action:'watchdog',enabled:f.enabled.checked?'1':'0',target:f.target.value.trim(),interval:f.interval.value,max_fail:f.max_fail.value,action_mode:f.action_mode.value});S.dirty=false;await refreshAll(true);ren();msg('Watchdog updated');}
  catch(err){msg(err.message);}
}
async function saveSshKeys(e){
  e.preventDefault();
  try{await postCtl({action:'ssh_keys',ssh_keys:$('sshkeys').value});S.dirty=false;await refreshAll(false);msg('Authorized keys saved');}
  catch(err){msg(err.message);}
}
async function saveRcLocal(e){
  e.preventDefault();
  try{await postCtl({action:'rc_local',rc_local:$('rclocal').value});S.dirty=false;await refreshAll(false);msg('Startup script saved');}
  catch(err){msg(err.message);}
}

function dlConfig(){
  const f=document.createElement('form');f.method='POST';f.action='/goform/sendFileForm';
  [['isconfig','1'],['filename','/tmp/configfile.conf']].forEach(([n,v])=>{const i=document.createElement('input');i.type='hidden';i.name=n;i.value=v;f.appendChild(i);});
  document.body.appendChild(f);f.submit();f.remove();
}
function restoreCfg(){
  const f=$('cfgf')?.files?.[0];if(!f)return msg('Select config file first');
  if(f.size===0||f.size>65536)return msg('Config file must be 1 B .. 64 KB');
  const fd=new FormData();fd.append('uploadSizeLimit','64');fd.append('configurationfile','1');fd.append('binary',f);
  const xhr=new XMLHttpRequest();xhr.open('POST','/goform/upldForm',true);
  xhr.upload.onprogress=e=>{if(e.lengthComputable)showModal('Restoring Configuration','Uploading '+f.name+'...',Math.round(e.loaded*100/e.total));};
  xhr.onload=()=>{
    if(xhr.status>=200&&xhr.status<400){
      const rt=xhr.responseText||'';
      const em=/error=([^"'&\r\n<]+)/i.exec(rt);
      if(em||rt.indexOf('reboot_page.asp')===-1){
        hideModal();
        let errMsg='Invalid or rejected configuration file';
        if(em&&em[1]){try{errMsg=decodeURIComponent(em[1].replace(/\+/g,' '));}catch{errMsg=em[1];}}
        msg('Restore failed: '+errMsg);
        return;
      }
      S.dirty=false;
      waitBusy('Restoring Configuration',42,null);
    }else{hideModal();msg('Restore upload failed (HTTP '+xhr.status+')');}
  };
  xhr.onerror=()=>{hideModal();msg('Upload connection lost');};
  showModal('Restoring Configuration','Uploading '+f.name+'...',5);xhr.send(fd);
}
function flashFw(){
  const f=$('fwf')?.files?.[0];if(!f)return msg('Select .bin or bootpImage file');
  if(f.size===0||f.size>3801088)return msg('Firmware image must be 1 B .. 3,801,088 B (3.625 MB max)');
  if(modalTimer){clearInterval(modalTimer);modalTimer=null;}
  const fd=new FormData();fd.append('page_name','admin/upgrade.asp');fd.append('uploadSizeLimit','10000');
  fd.append('remote_filename','/dev/mtdblock2');fd.append('validate_file_name','bootpImage');fd.append('binary',f);
  const xhr=new XMLHttpRequest();xhr.open('POST','/goform/upldImage',true);
  xhr.upload.onprogress=e=>{if(e.lengthComputable)showModal('Firmware Upgrade','Uploading '+f.name+'...',Math.round(e.loaded*100/e.total),'Do NOT power off device');};
  xhr.onerror=()=>{hideModal();msg('Firmware upload failed');};
  xhr.onload=()=>{
    if(xhr.status<200||xhr.status>=400){hideModal();msg('Firmware upload failed (HTTP '+xhr.status+')');return;}
    const rt=xhr.responseText||'';
    const em=/error=([^"'&\r\n<]+)/i.exec(rt);
    if(em){
      hideModal();
      let errMsg='Image rejected';
      try{errMsg=decodeURIComponent(em[1].replace(/\+/g,' ')).trim();}catch{errMsg=em[1].trim();}
      msg('Firmware upgrade failed: '+errMsg);
      return;
    }
    S.dirty=false;
    let waitTicks=0,errTicks=0,inFlight=false;
    modalTimer=setInterval(async()=>{
      if(inFlight)return;
      inFlight=true;
      try{
        const r=await fetch('/goform/updateBurnProgress',{method:'POST',credentials:'same-origin',body:'poll'});
        if(!r.ok){
          if(++errTicks>=10){hideModal();msg('Firmware status error (HTTP '+r.status+')');}
          return;
        }
        const parts=(await r.text()).trim().split(','),st=Number(parts[0]),pr=Number(parts[1]);
        if(isNaN(st)||isNaN(pr)){
          if(++errTicks>=10){hideModal();msg('Invalid firmware status response');}
          return;
        }
        errTicks=0;
        if(pr===-1||st===2){hideModal();msg('Invalid image or flash write failed!');return;}
        if((st===0||st===3)&&waitTicks++<90)return;
        if(waitTicks>=90){hideModal();msg('Firmware flash timed out');return;}
        if(st===4)showModal('Firmware Upgrade','Checking image CRC32...',15,'Do NOT power off device');
        else if(st===5||st===6)showModal('Firmware Upgrade',(st===6?'Verifying NOR flash: ':'Writing NOR flash (mtd2): ')+pr+'%',pr,'Do NOT power off device');
        else if(st===1&&pr===100){
          clearInterval(modalTimer);modalTimer=null;let sec=45;
          showModal('Firmware Complete','Rebooting WAP610N...',100,'Reconnecting in 45s...');
          modalTimer=setInterval(()=>{sec--;showModal('Rebooting Device',`Reconnecting in ${sec}s...`,100-Math.round(sec/45*100),'Wait for AP to boot');if(sec<=0){clearInterval(modalTimer);modalTimer=null;location.href='/index.html';}},1000);
        }
      }catch{
        if(++errTicks>=20){hideModal();msg('Lost connection during firmware flash');}
      }finally{inFlight=false;}
    },1500);
  };
  showModal('Firmware Upgrade','Uploading '+f.name+'...',2,'Do NOT power off device');xhr.send(fd);
}
function doFactory(){if(confirm('Reset ALL settings to factory defaults? Device will reboot to 192.168.1.1.'))applyGoForm('/goform/resetToDefault',{restoreTag:'AP'},'Factory Reset',45,'http://192.168.1.1/');}
function doReboot(){if(confirm('Reboot WAP610N now?'))applyGoForm('/goform/management',{rebootTag:'true'},'Rebooting Device',45);}
