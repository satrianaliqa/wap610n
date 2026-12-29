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
  const cf=S.cf,ex=S.ex||{},op=ex.opmode||{},rt=ex.router||{};
  const curMode=(rt.mode==='router'?'router':(rt.mode==='wisp'?'wisp':(cf.network_type==='0'?'sta_'+((op.bridge_mode==='2'||op.bridge_mode==='3')?op.bridge_mode:'4'):'ap')));
  const band=(cf.frequency_band==='0'?'0':'1');
  const qSecOpts=(cf.security_mode==='2'||cf.security_mode==='4')?[['keep','Keep Current ('+secName(cf.security_mode)+')'],['3','WPA2-Personal (AES)'],['1','Open (No Password)']]:[['3','WPA2-Personal (AES)'],['1','Open (No Password)']];
  const qSecCur=(cf.security_mode==='2'||cf.security_mode==='4')?'keep':(cf.security_mode==='1'?'1':'3');
  return `<div class="p"><h2>Quick Setup Wizard<span class="sub">Switching AP &harr; Station reboots mtlk.ko (~40s)</span></h2><form id="fqs" onsubmit="saveQuick(event)">
    <div class="mc">
      <label><input type="radio" name="qmode" value="router"${curMode==='router'?' checked':''} onchange="togQuick()"><div><b>Wireless Router (NAT)</b><div class="sub">eth0 WAN (NAT+SPI) &rarr; wlan0 Wi-Fi LAN</div></div></label>
      <label><input type="radio" name="qmode" value="wisp"${curMode==='wisp'?' checked':''} onchange="togQuick()"><div><b>WISP Client Router (NAT)</b><div class="sub">wlan0 Wi-Fi WAN (NAT+SPI) &rarr; eth0 LAN</div></div></label>
      <label><input type="radio" name="qmode" value="ap"${curMode==='ap'?' checked':''} onchange="togQuick()"><div><b>Access Point (Bridge)</b><div class="sub">Broadcast Wi-Fi bridged to Ethernet LAN</div></div></label>
      <label><input type="radio" name="qmode" value="sta_4"${curMode==='sta_4'?' checked':''} onchange="togQuick()"><div><b>Station Bridge</b><div class="sub">Join upstream Wi-Fi &amp; bridge to Ethernet</div></div></label>
      <label><input type="radio" name="qmode" value="sta_2"${curMode==='sta_2'?' checked':''} onchange="togQuick()"><div><b>Station L2-NAT</b><div class="sub">Multi-device wired bridge behind AP</div></div></label>
      <label><input type="radio" name="qmode" value="sta_3"${curMode==='sta_3'?' checked':''} onchange="togQuick()"><div><b>Station MAC Clone</b><div class="sub">Clone Ethernet MAC onto upstream Wi-Fi</div></div></label>
    </div>
    <div class="f">
      <label>Frequency Band</label><select name="band">${opt([['1','2.4 GHz (802.11b/g/n)'],['0','5 GHz (802.11a/n)']],band)}</select>
      <label>Network Name (SSID)</label><input name="essid" maxlength="32" value="${esc(cf.essid||'linksys')}" required>
      <label>Security</label><select name="sec_mode" id="qsec" onchange="togQuick()">${opt(qSecOpts,qSecCur)}</select>
      <label class="q-psk">Passphrase</label><input class="q-psk" type="password" name="psk" maxlength="64" value="${esc(cf.wpa_psk||'')}" placeholder="8-63 characters">
      <label class="q-wan">WAN Uplink Type</label><select class="q-wan" name="wan_proto" id="qwp" onchange="togQuick()">${opt([['dhcp','Automatic - DHCP Client'],['static','Static WAN IP']],rt.wan_proto||'dhcp')}</select>
      <label class="q-ws">WAN IPv4</label><input class="q-ws" name="wan_ip" value="${esc(rt.wan_ip||'')}">
      <label class="q-ws">WAN Subnet Mask</label><input class="q-ws" name="wan_mask" value="${esc(rt.wan_mask||'255.255.255.0')}">
      <label class="q-ws">WAN Gateway</label><input class="q-ws" name="wan_gw" value="${esc(rt.wan_gw||'')}">
      <label class="q-bm">Bridge IP Mode</label><select class="q-bm" name="ip_config_method" id="qipm" onchange="togQuick()">${opt([['1','Static IP'],['0','Automatic - DHCP Client']],cf.ip_config_method||'1')}</select>
      <label class="q-ip">LAN IPv4 (br0)</label><input class="q-ip" name="ip" value="${esc(cf.ip_lan||'192.168.1.1')}">
      <label class="q-ip">LAN Subnet Mask</label><input class="q-ip" name="subnet" value="${esc(cf.subnet_lan||'255.255.255.0')}">
      <label class="q-gw">LAN Gateway</label><input class="q-gw" name="gw" value="${esc((cf.default_gw&&cf.default_gw!=='0.0.0.0')?cf.default_gw:'')}" placeholder="Optional">
      <label class="q-dh">DHCP Server</label><label class="c q-dh"><input type="checkbox" name="dhcpd"${(ex.dhcp&&ex.dhcp.enabled)==='1'?' checked':''}>Enable local udhcpd on br0 LAN</label>
    </div>
    <div class="z"><button class="t p">Apply Quick Setup</button></div>
  </form></div>`;
}
function togQuick(){
  const sec=$('qsec')?.value||'3',ipm=$('qipm')?.value||'1',wp=$('qwp')?.value||'dhcp',qm=document.querySelector('input[name="qmode"]:checked')?.value||'ap';
  const isNat=(qm==='router'||qm==='wisp');
  document.querySelectorAll('.q-psk').forEach(x=>x.style.display=sec==='3'?'':'none');
  document.querySelectorAll('.q-wan').forEach(x=>x.style.display=isNat?'':'none');
  document.querySelectorAll('.q-ws').forEach(x=>x.style.display=(isNat&&wp==='static')?'':'none');
  document.querySelectorAll('.q-bm').forEach(x=>x.style.display=isNat?'none':'');
  document.querySelectorAll('.q-ip').forEach(x=>x.style.display=(isNat||ipm==='1')?'':'none');
  document.querySelectorAll('.q-gw').forEach(x=>x.style.display=(!isNat&&ipm==='1')?'':'none');
  document.querySelectorAll('.q-dh').forEach(x=>x.style.display=(isNat||(ipm==='1'&&qm==='ap'))?'':'none');
}
async function saveQuick(e){
  e.preventDefault();
  const f=e.target,qm=document.querySelector('input[name="qmode"]:checked')?.value||'ap';
  const isNat=(qm==='router'||qm==='wisp'),rmode=isNat?qm:'bridge';
  const nt=(qm==='router'||qm==='ap')?'2':'0',bm=(isNat||qm==='ap')?'4':qm.split('_')[1];
  const ipm=isNat?'1':f.ip_config_method.value,ip=f.ip.value.trim(),sub=f.subnet.value.trim(),gw=isNat?ip:f.gw.value.trim();
  const wp=isNat?f.wan_proto.value:'dhcp',wip=f.wan_ip.value.trim(),wmk=f.wan_mask.value.trim(),wgw=f.wan_gw.value.trim();
  const ssid=f.essid.value,sec=f.sec_mode.value,psk=f.psk.value;
  if(!ssid||ssid.length>32)return msg('SSID must be 1-32 chars');
  if(/["`$\\]/.test(ssid))return msg('SSID cannot contain ", `, $, or \\ in Quick Setup');
  if(sec==='3'&&!(psk.length>=8&&psk.length<=63)&&!/^[0-9A-Fa-f]{64}$/.test(psk))return msg('Passphrase must be 8-63 chars or 64 hex');
  if(ipm==='1'&&(!isIp(ip)||!isMask(sub)||(!isNat&&gw&&!isIp(gw))))return msg('Invalid LAN IP, Mask, or Gateway');
  if(isNat&&wp==='static'&&(!isIp(wip)||!isMask(wmk)||(wgw&&!isIp(wgw))))return msg('Invalid WAN Static IP/Mask/Gateway');
  const curNt=(S.cf.network_type==='0')?'0':'2';
  if(nt!==curNt&&!confirm('Changing AP/Station radio mode requires rebooting WAP610N (~40s). Continue?'))return;
  try{
    showModal('Quick Setup','Applying configuration...',15,'Please wait...');
    const allowDhcp=isNat||(ipm==='1'&&qm==='ap');
    const j=await postCtl({
      action:'quick_setup',router_mode:rmode,network_type:nt,bridge_mode:bm,band:f.band.value,essid:ssid,
      sec_mode:sec,psk:sec==='3'?psk:'',ip_config_method:ipm,ip,subnet:sub,gw,enabled:(allowDhcp&&f.dhcpd?.checked)?'1':'0',
      wan_proto:wp,wan_ip:wip,wan_mask:wmk,wan_gw:wgw
    });
    S.dirty=false;
    const newUrl=(ipm==='1'&&ip!==location.hostname)?`http://${ip}/index.html`:null;
    if(j.reboot){waitBusy('Rebooting into New Mode',42,newUrl);}
    else{waitBusy('Applying Quick Setup',12,newUrl,!newUrl);}
  }catch(err){hideModal();msg('Quick Setup failed: '+err.message);}
}
