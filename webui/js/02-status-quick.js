function pStatus(){
  const st=S.st,wf=S.wf,cf=S.cf,rm=S.rm,cl=S.cl,ex=S.ex,mem=st.mem_kb||{},tcp=st.tcp||{};
  const op=ex.opmode||{},dh=ex.dhcp||{},qos=ex.qos||{},dd=ex.ddns||{},wd=ex.watchdog||{},sys=ex.system||{},rt=ex.router||{};
  const usedMb=mem.total?(((mem.total-(mem.free||0)-(mem.buffers||0)-(mem.cached||0))/1024).toFixed(1)+' / '+(mem.total/1024).toFixed(1)+' MB'):'-';
  const wlan=wf.wlan0||{},eth=wf.eth0||{};
  const bmName={'4':'Bridge','2':'L2-NAT','3':'MAC Clone'}[op.bridge_mode]||'Bridge';
  const modeStr=rt.mode==='router'?'Wireless Router (NAT)':(rt.mode==='wisp'?'WISP Client Router (NAT)':((cf.network_type==='0'?'Station ':'Access Point ')+'('+bmName+')'));
  const bandStr=cf.frequency_band==='0'?'5 GHz (802.11a/n)':'2.4 GHz (802.11b/g/n)';
  const sjStr=rm.sshj?(rm.sshj_running?'<span class="u">Connected</span>':(rm.sshj_watchdog?'<span class="u w">Connecting</span>':'<span class="u w">Standby</span>')):'Off';
  const jffsPct=Number(sys.jffs_pct)||0;
  const jffsStr=sys.jffs_total_kb?(`${sys.jffs_used_kb}/${sys.jffs_total_kb} KB (${jffsPct}%)${sys.flash_save_err?' - ERR':''}`):'-';
  const apCard=kv('Access Point & System',[
    ['Op Mode',esc(modeStr)],
    ['Firmware',esc(cf.fw_date||st.version||'-')],
    ['Hostname',esc(st.hostname||cf.hostname||'-')],
    ['Device Time',esc(sys.now||'-'),'m'],
    ['Uptime','<b id="ut">'+esc(ut(S.upSec))+'</b>'],
    ['Load / RAM / FS',esc((st.load||'-')+' | '+usedMb+' | '+jffsStr),'m']
  ]);
  const dhcpBtns=(!rt.mode||rt.mode==='bridge')&&cf.ip_config_method==='0'?`<div class="r"><button class="t s" onclick="dhcpAct('renew')">Renew</button><button class="t s" onclick="dhcpAct('release')">Release</button><button class="t s" onclick="refreshAll().then(ren)">Refresh</button></div>`:`<button class="t s" onclick="refreshAll().then(ren)">Refresh</button>`;
  const netCard=kv('Network (br0 LAN)',[
    ['IP Mode',(!rt.mode||rt.mode==='bridge')?(cf.ip_config_method==='0'?'DHCP Client':'Static IP'):'Static Router LAN'],
    ['Bridge IPv4',esc(st.ip||cf.ip_lan||'-'),'m'],
    ['Mask / GW',esc((st.mask||cf.subnet_lan||'-')+' / '+(st.gateway||cf.default_gw||'-')),'m'],
    ['DNS',esc([st.dns1||cf.dns1,st.dns2||cf.dns2].filter(Boolean).filter((v,i,a)=>a.indexOf(v)===i).join(', ')||'-'),'m'],
    ['Local MAC',esc(st.mac||cf.mac_lan||'-'),'m'],
    ['eth0 I/O',esc(fmtB(eth.rx_bytes)+' / '+fmtB(eth.tx_bytes)+' ('+fmtR(S.ioRate.erx)+' / '+fmtR(S.ioRate.etx)+')'),'m']
  ],dhcpBtns);
  const wifiCard=kv('Wireless (wlan0)',[
    ['Band',esc(bandStr)],
    ['SSID',esc(wf.essid||cf.essid||'-')],
    ['Channel / Reg',esc(chName(cf.live_channel||wf.channel||cf.channel)+' ('+(cf.channel_bonding==='1'?'40MHz':'20MHz')+') | '+(cf.live_country||cf.country||'-'))],
    ['Security',esc(secName(cf.security_mode))],
    ['BSSID / ACL',esc((wf.bssid||cf.bssid||'-')+' | '+({'1':'Whitelist','2':'Blacklist'}[ex.acl&&ex.acl.mode]||'ACL Off')),'m'],
    ['wlan0 I/O',esc(fmtB(wlan.rx_bytes)+' / '+fmtB(wlan.tx_bytes)+' ('+fmtR(S.ioRate.wrx)+' / '+fmtR(S.ioRate.wtx)+')'),'m']
  ]);
  const svcCard=kv('Services & Guards',[
    ['SSH / Telnet',`SSH:${rm.ssh?'On (22)':'Off'} | Tel:${rm.telnet?'On (23)':'Off'}`],
    ['DHCP / UPnP',`DHCPD:${dh.running?'On':'Off'} | UPnP:${rm.upnp?'On':'Off'}`],
    ['QoS / VLANs',`QoS:${qos.enabled==='1'?(esc(qos.down_kbps)+'/'+esc(qos.up_kbps)+'k'):'WMM'} | VLANs:${(ex.vlans||[]).length}`],
    ['NAT / SPI',rt.mode&&rt.mode!=='bridge'?`NAT:${rt.has_nat?'On':'No'} | SPI:${rt.spi==='1'?'On':'Off'} (${Number(rt.conntrack_count)||0} ct)`:'Bridge L2 Mode'],
    ['DDNS / Wdog',`DDNS:${dd.running?'On':'Off'} | Wdog:${wd.running?'On':'Off'}`],
    ['SSH-J / LEDs',`${sjStr} | LEDs:${sys.led_night==='1'?'Night':'Normal'} | ${cl.length} br`]
  ]);
  const wanBtns=rt.wan_proto!=='static'?`<div class="r"><button class="t s" onclick="wanAct('renew')">Renew</button><button class="t s" onclick="wanAct('release')">Release</button></div>`:'';
  const wanCard=(rt.mode&&rt.mode!=='bridge')?kv('WAN Uplink ('+(rt.wan_if||'eth0')+')',[
    ['Protocol',rt.wan_proto==='static'?'Static IP':'DHCP Client'],
    ['WAN IPv4',esc(rt.live_wan_ip||rt.wan_ip||'Pending...'),'m'],
    ['Mask / GW',esc((rt.live_wan_mask||rt.wan_mask||'-')+' / '+(rt.live_wan_gw||rt.wan_gw||'-')),'m'],
    ['WAN DNS',esc(rt.live_wan_dns||[rt.wan_dns1,rt.wan_dns2].filter(Boolean).join(' ')||'-'),'m'],
    ['Conntrack / DMZ',esc((rt.conntrack_count||0)+' sessions | DMZ: '+(rt.dmz_ip||'Off')),'m']
  ],wanBtns):'';
  const clRows=cl.length?cl.map((c,i)=>`<tr><td>${i+1}</td><td>${esc(c.name||'-')}</td><td class="m">${esc(c.mac)}</td><td class="m">${esc(c.ip||'-')}</td><td><span class="u${c.iface==='LAN'?' w':''}">${esc(c.iface)}</span></td><td><button type="button" class="t s" onclick="sendWol('${esc(c.mac)}')">WoL</button></td></tr>`).join(''):`<tr><td colspan="6" class="sub">No external bridge clients recorded yet.</td></tr>`;
  const clCard=`<div class="p"><h2>Connected Clients (br0)<button class="t s" onclick="getJ('/api/clients.json').then(d=>{S.cl=d.clients||[];ren();msg('Refreshed')}).catch(e=>msg(e.message))">Refresh</button></h2><table><thead><tr><th>#</th><th>Name</th><th>MAC Address</th><th>IPv4</th><th>Iface</th><th></th></tr></thead><tbody>${clRows}</tbody></table></div>`;
  const al=dh.active_leases||[];
  const lsCard=(dh.enabled==='1'||al.length)?`<div class="p"><h2>Active DHCP Leases<small class="sub">${al.length} active</small></h2><table><thead><tr><th>MAC Address</th><th>Assigned IPv4</th><th>Expires In</th></tr></thead><tbody>${al.length?al.map(x=>`<tr><td class="m">${esc(x.mac)}</td><td class="m">${esc(x.ip)}</td><td class="m">${esc(x.expires)}</td></tr>`).join(''):'<tr><td colspan="3" class="sub">No active dynamic leases.</td></tr>'}</tbody></table></div>`:'';
  return `<div class="g">${apCard}${netCard}${wifiCard}${svcCard}</div>${wanCard}${clCard}${lsCard}`;
}

async function dhcpAct(cmd){
  try{await postCtl({action:'dhcp_action',cmd});msg('Sent DHCP '+cmd+' signal');setTimeout(()=>refreshAll().then(ren),2500);}
  catch(e){msg(e.message);}
}
async function wanAct(cmd){
  try{await postCtl({action:'wan_action',cmd});msg('Sent WAN DHCP '+cmd+' signal');setTimeout(()=>refreshAll().then(ren),3000);}
  catch(e){msg(e.message);}
}
async function sendWol(mac){
  try{await postCtl({action:'wol',mac});msg('Sent WoL magic packet to '+mac);}
  catch(e){msg('WoL failed: '+e.message);}
}

function pQuick(){
  const cf=S.cf,wf=S.wf||{},ex=S.ex||{},op=ex.opmode||{},rt=ex.router||{};
  const curMode=(rt.mode==='router'?'router':(rt.mode==='wisp'?'wisp':(cf.network_type==='0'?'sta_'+((op.bridge_mode==='2'||op.bridge_mode==='3')?op.bridge_mode:'4'):'ap')));
  const curModeLabel={'router':'Wireless Router (NAT)','wisp':'WISP Client Router (NAT)','ap':'Access Point (Bridge)','sta_4':'Station Bridge','sta_2':'Station L2-NAT','sta_3':'Station MAC Clone'}[curMode]||'Access Point';
  const band=(cf.frequency_band==='0'?'0':'1');
  const isMixed=(cf.security_mode==='3'&&(cf.wpa_pers_mode==='3'||cf.wpa_pers_enc==='2'));
  const qSecOpts=(cf.security_mode==='2'||cf.security_mode==='4')
    ?[['keep','Keep Current ('+secName(cf.security_mode)+')'],['3m','WPA/WPA2 Mixed (Auto)'],['3','WPA2-Personal (AES)'],['1','Open (No Password)']]
    :[['3m','WPA/WPA2 Mixed (Auto)'],['3','WPA2-Personal (AES)'],['1','Open (No Password)']];
  const qSecCur=(cf.security_mode==='2'||cf.security_mode==='4')?'keep':(cf.security_mode==='1'?'1':(isMixed?'3m':'3'));
  const bridgeGw=(cf.default_gw&&cf.default_gw!=='0.0.0.0'&&cf.default_gw!==cf.ip_lan)?cf.default_gw:'';
  const liveCh=cf.live_channel||wf.channel||cf.channel||'Auto';
  const liveLink=wf.essid?`${esc(wf.essid)} (Ch ${esc(liveCh)}${wf.bssid?' · '+esc(wf.bssid):''})`:'Not associated';
  const wanChip=(rt.mode&&rt.mode!=='bridge')?` · WAN: <b>${esc(rt.live_wan_ip||'Pending...')}</b>`:'';
  const macCloneVal=(op.mac_cloning_addr&&op.mac_cloning_addr!=='0')?op.mac_cloning_addr:'';
  return `<div class="p"><h2>Quick Setup Wizard<span class="sub">Active: ${esc(curModeLabel)}</span></h2>
    <div class="qsum"><div><b>Live:</b> ${liveLink}${wanChip}</div><div id="qsum" class="sub"></div></div>
    <form id="fqs" onsubmit="saveQuick(event)">
    <div class="mc">
      <label><input type="radio" name="qmode" value="router"${curMode==='router'?' checked':''} onchange="togQuick()"><div><b>Wireless Router (NAT)</b><div class="sub">eth0 WAN (NAT+SPI) &rarr; wlan0 Wi-Fi LAN</div></div></label>
      <label><input type="radio" name="qmode" value="wisp"${curMode==='wisp'?' checked':''} onchange="togQuick()"><div><b>WISP Client Router (NAT)</b><div class="sub">wlan0 Wi-Fi WAN (NAT+SPI) &rarr; eth0 LAN</div></div></label>
      <label><input type="radio" name="qmode" value="ap"${curMode==='ap'?' checked':''} onchange="togQuick()"><div><b>Access Point (Bridge)</b><div class="sub">Broadcast Wi-Fi bridged to Ethernet LAN</div></div></label>
      <label><input type="radio" name="qmode" value="sta_4"${curMode==='sta_4'?' checked':''} onchange="togQuick()"><div><b>Station Bridge</b><div class="sub">Join upstream Wi-Fi &amp; bridge to Ethernet</div></div></label>
      <label><input type="radio" name="qmode" value="sta_2"${curMode==='sta_2'?' checked':''} onchange="togQuick()"><div><b>Station L2-NAT</b><div class="sub">Multi-device wired bridge behind AP</div></div></label>
      <label><input type="radio" name="qmode" value="sta_3"${curMode==='sta_3'?' checked':''} onchange="togQuick()"><div><b>Station MAC Clone</b><div class="sub">Clone Ethernet MAC onto upstream Wi-Fi</div></div></label>
    </div>
    <div class="q-sta" style="margin-bottom:8px">
      <div class="r" style="justify-content:space-between;margin-bottom:4px"><span class="sub">Nearby Wi-Fi Scanner (auto-fills SSID, band, security &amp; BSSID)</span><button type="button" class="t s" id="qscan_btn" onclick="quickScan()">Scan Nearby Wi-Fi</button></div>
      <div id="qscan_box">${qScanHtml()}</div>
    </div>
    <div class="f">
      <label>Frequency Band</label><select name="band" id="qband" onchange="togQuick()">${opt([['1','2.4 GHz (802.11b/g/n)'],['0','5 GHz (802.11a/n)']],band)}</select>
      <label>Network Name (SSID)</label><input name="essid" id="qssid" maxlength="32" value="${esc(cf.essid||'linksys')}" required>
      <label class="q-sta">Target BSSID</label><input class="q-sta" name="bssid" id="qbssid" maxlength="17" value="${esc(cf.bssid||'')}" placeholder="Optional AA:BB:CC:DD:EE:FF (auto if blank)">
      <label class="q-mc">Clone MAC Addr</label><input class="q-mc" name="mac_cloning_addr" id="qmac" maxlength="17" value="${esc(macCloneVal)}" placeholder="Auto-detect first LAN MAC if blank">
      <label>Security</label><select name="sec_mode" id="qsec" onchange="togQuick()">${opt(qSecOpts,qSecCur)}</select>
      <label class="q-psk">Passphrase</label><div class="r q-psk"><input type="password" id="qpsk" name="psk" maxlength="64" value="${esc(cf.wpa_psk||'')}" placeholder="8-63 characters"><button type="button" class="t s" onclick="const e=$('qpsk');e.type=e.type==='password'?'text':'password'">Show</button></div>
      <label class="q-wan">WAN Uplink Type</label><select class="q-wan" name="wan_proto" id="qwp" onchange="togQuick()">${opt([['dhcp','Automatic - DHCP Client'],['static','Static WAN IP']],rt.wan_proto||'dhcp')}</select>
      <label class="q-ws">WAN IPv4</label><input class="q-ws" name="wan_ip" value="${esc(rt.wan_ip||'')}">
      <label class="q-ws">WAN Subnet Mask</label><input class="q-ws" name="wan_mask" value="${esc(rt.wan_mask||'255.255.255.0')}">
      <label class="q-ws">WAN Gateway</label><input class="q-ws" name="wan_gw" value="${esc(rt.wan_gw||'')}">
      <label class="q-wan">WAN DNS 1 / 2</label><div class="r q-wan"><input name="wan_dns1" value="${esc(rt.wan_dns1||'1.1.1.1')}" placeholder="Primary DNS"><input name="wan_dns2" value="${esc(rt.wan_dns2||'8.8.8.8')}" placeholder="Secondary DNS"></div>
      <label class="q-bm">Bridge IP Mode</label><select class="q-bm" name="ip_config_method" id="qipm" onchange="togQuick()">${opt([['1','Static IP'],['0','Automatic - DHCP Client']],cf.ip_config_method||'1')}</select>
      <label class="q-ip">LAN IPv4 (br0)</label><input class="q-ip" name="ip" value="${esc(cf.ip_lan||'192.168.1.1')}">
      <label class="q-ip">LAN Subnet Mask</label><input class="q-ip" name="subnet" value="${esc(cf.subnet_lan||'255.255.255.0')}">
      <label class="q-gw">LAN Gateway</label><input class="q-gw" name="gw" value="${esc(bridgeGw)}" placeholder="Optional">
      <label class="q-dh">DHCP Server</label><div class="q-dh"><label class="c"><input type="checkbox" name="dhcpd"${(ex.dhcp&&ex.dhcp.enabled)==='1'?' checked':''}>Enable local udhcpd on br0 LAN</label><div class="sub" id="qdh_hint"></div></div>
    </div>
    <div class="z"><button class="t p" id="qbtn">Apply Quick Setup</button></div>
  </form></div>`;
}
function qScanHtml(){
  const aps=S.aps||[];
  if(!aps.length)return '';
  const rows=aps.slice(0,12).map((a,i)=>`<tr><td>${esc(a.ssid||'<hidden>')}</td><td class="m">${esc(a.ch||'-')}</td><td>${esc(a.sig||'-')}</td><td>${esc(a.enc||'Open')}</td><td class="r"><button type="button" class="t s" onclick="pickQuickAp(${i})">Select</button></td></tr>`).join('');
  return `<table><thead><tr><th>SSID</th><th>Ch</th><th>Signal</th><th>Security</th><th></th></tr></thead><tbody>${rows}</tbody></table>`;
}
async function quickScan(){
  const btn=$('qscan_btn'),box=$('qscan_box');
  if(btn){btn.disabled=true;btn.textContent='Scanning...';}
  try{
    msg('Scanning nearby Wi-Fi...');
    const html=await postForm('/goform/updateSiteSurvey',{req:'scan'});
    const doc=new DOMParser().parseFromString(html,'text/html'),cntEl=doc.getElementById('arrayCount'),cnt=cntEl?(parseInt(cntEl.value,10)||0):64,list=[];
    for(let i=0;i<cnt;i++){
      const eEl=doc.getElementById('ESSID_'+i),bEl=doc.getElementById('BSSID_'+i),cEl=doc.getElementById('channel_'+i),tEl=doc.getElementById('encryType_'+i),sEl=doc.getElementById('singalLevel_'+i)||doc.getElementById('signalLevel_'+i);
      if(!eEl&&!bEl)continue;
      list.push({ssid:(eEl?eEl.textContent.replace(/[\r\n]/g,''):''),bssid:bEl?bEl.value.trim():'',ch:cEl?cEl.value.trim():'',sig:sEl?sEl.textContent.trim():'-',enc:tEl?tEl.value.trim():'Disabled'});
    }
    S.aps=list;
    if(box)box.innerHTML=list.length?qScanHtml():'<div class="sub">No networks found. Try switching band and scanning again.</div>';
    msg(`Found ${list.length} networks`);
  }catch(err){msg('Scan failed: '+err.message);}
  finally{if(btn){btn.disabled=false;btn.textContent='Scan Nearby Wi-Fi';}}
}
function pickQuickAp(i){
  const a=(S.aps||[])[i];if(!a)return;
  if(a.enc&&a.enc.indexOf('Enterprise')!==-1)return msg('Enterprise 802.1X requires the Wireless tab');
  if(a.enc==='WEP')return msg('WEP networks require the Wireless tab');
  if($('qssid'))$('qssid').value=a.ssid||'';
  if($('qband')&&a.ch) $('qband').value=(parseInt(a.ch,10)>14)?'0':'1';
  if($('qbssid'))$('qbssid').value='';
  if($('qsec')){
    if(a.enc==='Disabled'||a.enc==='Open')$('qsec').value='1';
    else if(a.enc&&a.enc.indexOf('Mixed')!==-1)$('qsec').value='3m';
    else $('qsec').value='3';
  }
  S.dirty=true;togQuick();
  if($('qsec')&&($('qsec').value==='3'||$('qsec').value==='3m')&&$('qpsk'))$('qpsk').focus();
  msg('Selected '+(a.ssid||a.bssid)+' — enter passphrase if needed');
}
function togQuick(){
  const sec=$('qsec')?.value||'3',ipm=$('qipm')?.value||'1',wp=$('qwp')?.value||'dhcp',qm=document.querySelector('input[name="qmode"]:checked')?.value||'ap';
  const band=$('qband')?.value||'1';
  const isNat=(qm==='router'||qm==='wisp'),isSta=(qm==='wisp'||qm.indexOf('sta_')===0),isMc=(qm==='sta_3');
  const isPsk=(sec==='3'||sec==='3m');
  document.querySelectorAll('#fqs .mc label').forEach(lb=>{const inp=lb.querySelector('input');lb.classList.toggle('on',Boolean(inp&&inp.checked));});
  document.querySelectorAll('.q-psk').forEach(x=>x.style.display=isPsk?'':'none');
  document.querySelectorAll('.q-sta').forEach(x=>x.style.display=isSta?'':'none');
  document.querySelectorAll('.q-mc').forEach(x=>x.style.display=isMc?'':'none');
  document.querySelectorAll('.q-wan').forEach(x=>x.style.display=isNat?'':'none');
  document.querySelectorAll('.q-ws').forEach(x=>x.style.display=(isNat&&wp==='static')?'':'none');
  document.querySelectorAll('.q-bm').forEach(x=>x.style.display=isNat?'none':'');
  document.querySelectorAll('.q-ip').forEach(x=>x.style.display=(isNat||ipm==='1')?'':'none');
  document.querySelectorAll('.q-gw').forEach(x=>x.style.display=(!isNat&&ipm==='1')?'':'none');
  document.querySelectorAll('.q-dh').forEach(x=>x.style.display=(isNat||(ipm==='1'&&qm==='ap'))?'':'none');
  const hint=$('qdh_hint');
  if(hint){
    if(isNat)hint.textContent='DHCP pool auto-syncs if you change LAN IPv4 subnet.';
    else if(qm==='ap')hint.textContent='Optional local DHCP server on br0 LAN.';
    else hint.textContent='';
  }
  const curNt=(S.cf.network_type==='0')?'0':'2',curBand=(S.cf.frequency_band==='0')?'0':'1',curRm=((S.ex&&S.ex.router&&S.ex.router.mode)||'bridge');
  const tgtNt=isSta?'0':'2',tgtRm=isNat?qm:'bridge';
  const willReboot=(tgtNt!==curNt)||(band!==curBand)||((tgtRm==='wisp')!==(curRm==='wisp'));
  const desc={
    router:'WAN: eth0 → NAT+SPI → LAN: br0 (wlan0)',
    wisp:'WAN: wlan0 (Wi-Fi Client) → NAT+SPI → LAN: br0 (eth0)',
    ap:'L2 Bridge: wlan0 AP ↔ eth0 on br0',
    sta_4:'L2 Bridge: wlan0 Client ↔ eth0 (local DHCP auto-off)',
    sta_2:'L2-NAT Client: wlan0 ↔ eth0 (local DHCP auto-off)',
    sta_3:'MAC Clone Client: wlan0 ↔ eth0 (local DHCP auto-off)'
  }[qm]||'';
  if($('qsum'))$('qsum').innerHTML=`<b>Target:</b> ${esc(desc)}${willReboot?' <span class="u w">Reboot ~40s</span>':' <span class="u">Live Apply</span>'}`;
  if($('qbtn'))$('qbtn').textContent=willReboot?'Save & Reboot into Mode':'Apply Quick Setup';
}
async function saveQuick(e){
  e.preventDefault();
  const f=e.target,qm=document.querySelector('input[name="qmode"]:checked')?.value||'ap';
  const isNat=(qm==='router'||qm==='wisp'),rmode=isNat?qm:'bridge';
  const nt=(qm==='router'||qm==='ap')?'2':'0',bm=(isNat||qm==='ap')?'4':qm.split('_')[1];
  const ipm=isNat?'1':f.ip_config_method.value,ip=f.ip.value.trim(),sub=f.subnet.value.trim(),gw=isNat?ip:f.gw.value.trim();
  const wp=isNat?f.wan_proto.value:'dhcp',wip=f.wan_ip.value.trim(),wmk=f.wan_mask.value.trim(),wgw=f.wan_gw.value.trim();
  const wd1=isNat?f.wan_dns1.value.trim():'',wd2=isNat?f.wan_dns2.value.trim():'';
  const ssid=f.essid.value,bssid=(nt==='0'&&f.bssid)?f.bssid.value.trim():'',macClone=(bm==='3'&&f.mac_cloning_addr)?f.mac_cloning_addr.value.trim():'0';
  const sec=f.sec_mode.value,psk=f.psk.value,band=f.band.value;
  if(!ssid||ssid.length>32)return msg('SSID must be 1-32 chars');
  if(/["`$\\]/.test(ssid))return msg('SSID cannot contain ", `, $, or \\ in Quick Setup');
  if(bssid&&!isMac(bssid))return msg('Invalid BSSID MAC format');
  if(macClone&&macClone!=='0'&&!isMac(macClone))return msg('Invalid cloned MAC format');
  if((sec==='3'||sec==='3m')&&!(psk.length>=8&&psk.length<=63)&&!/^[0-9A-Fa-f]{64}$/.test(psk))return msg('Passphrase must be 8-63 chars or 64 hex');
  if(ipm==='1'){
    if(!isIp(ip)||!isMask(sub))return msg('Invalid LAN IP or Subnet Mask');
    if(!isNat&&gw&&(!isIp(gw)||!sameSub(ip,gw,sub)))return msg('LAN Gateway must be valid and in the same subnet');
  }
  if(isNat){
    if(wp==='static'){
      if(!isIp(wip)||!isMask(wmk)||(wgw&&!isIp(wgw)))return msg('Invalid WAN Static IP/Mask/Gateway');
      if(wip===ip)return msg('WAN IPv4 cannot equal LAN IPv4');
    }
    if((wd1&&!isIp(wd1))||(wd2&&!isIp(wd2)))return msg('Invalid WAN DNS IP');
  }
  const curNt=(S.cf.network_type==='0')?'0':'2',curBand=(S.cf.frequency_band==='0')?'0':'1',curRm=((S.ex&&S.ex.router&&S.ex.router.mode)||'bridge');
  const willReboot=(nt!==curNt)||(band!==curBand)||((rmode==='wisp')!==(curRm==='wisp'));
  if(willReboot&&!confirm('This change requires rebooting WAP610N (~40s) to reconfigure the radio/bridge. Continue?'))return;
  try{
    showModal('Quick Setup','Applying configuration...',15,'Please wait...');
    const allowDhcp=isNat||(ipm==='1'&&qm==='ap');
    const j=await postCtl({
      action:'quick_setup',router_mode:rmode,network_type:nt,bridge_mode:bm,band,essid:ssid,
      bssid,mac_cloning_addr:macClone,sec_mode:sec,psk:(sec==='3'||sec==='3m')?psk:'',
      ip_config_method:ipm,ip,subnet:sub,gw,enabled:(allowDhcp&&f.dhcpd?.checked)?'1':'0',
      wan_proto:wp,wan_ip:wip,wan_mask:wmk,wan_gw:wgw,wan_dns1:wd1,wan_dns2:wd2
    });
    S.dirty=false;
    const newUrl=(ipm==='1'&&ip!==location.hostname)?`http://${ip}/index.html`:null;
    if(j.reboot){waitBusy('Rebooting into New Mode',45,newUrl);}
    else{waitBusy('Applying Quick Setup',12,newUrl,!newUrl);}
  }catch(err){hideModal();msg('Quick Setup failed: '+err.message);}
}
