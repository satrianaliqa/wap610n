function rtRowsHtml(){return S.rtList.length?S.rtList.map((r,i)=>`<tr><td class="m">${esc(r.dest)}</td><td class="m">${esc(r.mask)}</td><td class="m">${esc(r.gw)}</td><td>${esc(r.iface)}</td><td class="m">${esc(r.metric)}</td><td><button type="button" class="t d s" onclick="delRoute(${i})">Del</button></td></tr>`).join(''):'<tr><td colspan="6" class="sub">No custom static routes defined.</td></tr>';}
function vlRowsHtml(){return S.vlList.length?S.vlList.map((v,i)=>`<tr><td class="m">${esc(v.iface+'.'+v.vid)}</td><td>${esc(v.mode)}</td><td class="m">${esc(v.mode==='routed'?(v.ip+'/'+v.mask):'Bridged to br0')}</td><td><button type="button" class="t d s" onclick="delVlan(${i})">Del</button></td></tr>`).join(''):'<tr><td colspan="4" class="sub">No 802.1Q VLAN tags configured.</td></tr>';}
function updRtTable(){if($('rt_tb'))$('rt_tb').innerHTML=rtRowsHtml();if($('rt_cnt'))$('rt_cnt').textContent=S.rtList.length;}
function updVlTable(){if($('vl_tb'))$('vl_tb').innerHTML=vlRowsHtml();}
function pRouting(){
  const ex=S.ex,qos=ex.qos||{},dd=ex.ddns||{},sys=ex.system||{};
  const rtRows=rtRowsHtml();
  const vlRows=vlRowsHtml();
  const ddProv=dd.provider||'noip';
  const rtIfOpts=[['br0','br0'],['eth0','eth0'],['wlan0','wlan0'],...S.vlList.map(v=>['eth0.'+v.vid,'eth0.'+v.vid])];
  return `<div class="p"><h2>Static Routes (<span id="rt_cnt">${S.rtList.length}</span>/16)<span class="sub">Auto-enables ip_forward when active</span></h2><form onsubmit="saveRoutes(event)">
    <table><thead><tr><th>Destination</th><th>Netmask</th><th>Gateway</th><th>Iface</th><th>Metric</th><th></th></tr></thead><tbody id="rt_tb">${rtRows}</tbody></table>
    <div class="r" style="margin-top:6px"><input id="rt_dst" placeholder="10.0.0.0"><input id="rt_msk" placeholder="255.255.255.0"><input id="rt_gw" placeholder="192.168.1.254"><select id="rt_if">${opt(rtIfOpts,'br0')}</select><input id="rt_met" type="number" min="0" max="9999" value="0" style="max-width:65px"><button type="button" class="t" onclick="addRoute()">+ Add</button></div>
    <div class="z"><button class="t p">Save &amp; Apply Routes</button></div></form></div>

  <div class="p"><h2>802.1Q VLAN Tagging (eth0)<span class="u${sys.has_vlan_mod?'':' w'}">${sys.has_vlan_mod?'8021q.ko Ready':'Module Missing'}</span></h2><form onsubmit="saveVlans(event)">
    <table><thead><tr><th>Sub-Iface</th><th>Mode</th><th>Assignment</th><th></th></tr></thead><tbody id="vl_tb">${vlRows}</tbody></table>
    <div class="r" style="margin-top:6px"><input id="vl_id" type="number" min="2" max="4094" placeholder="VID (2-4094)"><select id="vl_md" onchange="$('vl_ipb').style.display=this.value==='routed'?'':'none'">${opt([['bridge','Bridge to br0'],['routed','Routed L3']],'bridge')}</select><span id="vl_ipb" class="r" style="display:none"><input id="vl_ip" placeholder="192.168.10.1"><input id="vl_msk" value="255.255.255.0"></span><button type="button" class="t" onclick="addVlan()">+ Add</button></div>
    <div class="z"><button class="t p">Save &amp; Apply VLANs</button></div></form></div>

  <div class="p"><h2>Bandwidth Limiter (Linux tc CBQ)<span class="u${qos.enabled==='1'?'':' w'}">${qos.enabled==='1'?'Active':'WMM Default'}</span></h2><form onsubmit="saveQos(event)"><div class="f">
    <label>Rate Shaper</label><label class="c"><input type="checkbox" name="enabled"${qos.enabled==='1'?' checked':''}>Enable CBQ bandwidth cap (0 = unlimited)</label>
    <label>Wi-Fi Down Cap (kbps)</label><input name="down_kbps" type="number" min="0" max="100000" value="${esc(qos.down_kbps||'0')}">
    <label>LAN Up Cap (kbps)</label><input name="up_kbps" type="number" min="0" max="100000" value="${esc(qos.up_kbps||'0')}">
  </div><div class="z"><button class="t p">Apply QoS Shaper</button></div></form></div>

  <div class="p"><h2>Dynamic DNS Updater<span class="u${dd.running?'':' w'}">${dd.running?'Active':'Stopped'}</span></h2><form onsubmit="saveDdns(event,0)"><div class="f">
    <label>Service</label><label class="c"><input type="checkbox" id="dd_en"${dd.enabled==='1'?' checked':''}>Enable periodic DDNS updater</label>
    <label>Provider</label><select id="dd_pv" onchange="togDdns()">${opt([['noip','No-IP (HTTP)'],['dyndns','DynDNS (HTTP)'],['custom','Custom HTTP URL'],['duckdns','DuckDNS (HTTP only - no TLS)']],ddProv)}</select>
    <label class="dd-h">Hostname / Domain</label><input class="dd-h" id="dd_hn" value="${esc(dd.hostname||'')}" placeholder="myrouter or myhost.ddns.net">
    <label class="dd-tk">Token</label><input class="dd-tk" type="password" id="dd_tk" placeholder="${dd.has_token?'(stored - leave blank to keep)':'DuckDNS token'}">
    <label class="dd-up">Username / Pass</label><div class="r dd-up"><input id="dd_un" value="${esc(dd.username||'')}" placeholder="Username"><input type="password" id="dd_pw" placeholder="${dd.has_pass?'(stored - leave blank to keep)':'Password'}"></div>
    <label class="dd-cu">Custom URL</label><input class="dd-cu" id="dd_cu" value="${esc(dd.custom_url||'')}" oninput="togDdns()" placeholder="http://example.com/update?token=... (HTTP only)">
    <label>Interval / Status</label><div class="r"><input id="dd_iv" type="number" min="300" max="86400" value="${esc(dd.interval||'600')}" style="max-width:100px"><code id="dd_st">${esc(dd.status||'No update run yet')}</code></div>
  </div><div id="dd_tls_warn" class="sub" style="display:none;color:#b45309;margin-top:4px">Note: Device firmware has no TLS/HTTPS client; HTTPS endpoints will fail unless routed via an HTTP proxy.</div><div class="z"><button type="button" class="t" onclick="saveDdns(null,1)">Save &amp; Update Now</button><button class="t p">Save DDNS</button></div></form></div>`;
}
function togDdns(){
  const p=$('dd_pv')?.value||'noip';
  document.querySelectorAll('.dd-h').forEach(x=>x.style.display=p!=='custom'?'':'none');
  document.querySelectorAll('.dd-tk').forEach(x=>x.style.display=p==='duckdns'?'':'none');
  document.querySelectorAll('.dd-up').forEach(x=>x.style.display=(p==='noip'||p==='dyndns')?'':'none');
  document.querySelectorAll('.dd-cu').forEach(x=>x.style.display=p==='custom'?'':'none');
  if($('dd_tls_warn'))$('dd_tls_warn').style.display=(p==='duckdns'||(p==='custom'&&/^https:/i.test($('dd_cu')?.value||'')))?'':'none';
}
function delRoute(i){S.rtList.splice(i,1);S.dirty=true;updRtTable();}
function addRoute(){
  const dest=$('rt_dst').value.trim(),mask=$('rt_msk').value.trim(),gw=$('rt_gw').value.trim()||'0.0.0.0',iface=$('rt_if').value,metric=$('rt_met').value||'0';
  if(!isIp(dest)||!isMask(mask)||(gw!=='0.0.0.0'&&!isIp(gw)))return msg('Invalid route IP/mask/gateway');
  if(S.rtList.length>=16)return msg('Max 16 routes');
  S.rtList.push({dest,mask,gw,iface,metric});S.dirty=true;
  $('rt_dst').value='';$('rt_msk').value='';$('rt_gw').value='';$('rt_met').value='0';
  updRtTable();
}
async function saveRoutes(e){
  e.preventDefault();
  try{msg('Applying static routes...');await postCtl({action:'routes',routes:S.rtList.map(r=>`${r.dest}|${r.mask}|${r.gw}|${r.iface}|${r.metric}`).join('\n')});S.dirty=false;await refreshAll(true);ren();msg('Static routes updated');}
  catch(err){msg(err.message);}
}
function delVlan(i){S.vlList.splice(i,1);S.dirty=true;updVlTable();}
function addVlan(){
  const vid=Number($('vl_id').value),mode=$('vl_md').value,ip=$('vl_ip').value.trim(),mask=$('vl_msk').value.trim();
  if(isNaN(vid)||vid<2||vid>4094)return msg('VLAN ID must be 2-4094');
  if(mode==='routed'&&(!isIp(ip)||!isMask(mask)))return msg('Routed VLAN needs valid IP & mask');
  if(S.vlList.some(x=>Number(x.vid)===vid))return msg('Duplicate VLAN ID');
  if(S.vlList.length>=8)return msg('Max 8 VLANs');
  S.vlList.push({vid:String(vid),iface:'eth0',mode,ip,mask});S.dirty=true;
  $('vl_id').value='';$('vl_ip').value='';
  updVlTable();
}
async function saveVlans(e){
  e.preventDefault();
  try{msg('Applying 802.1Q VLANs...');await postCtl({action:'vlan',vlans:S.vlList.map(v=>`${v.vid}|eth0|${v.mode}|${v.ip}|${v.mask}`).join('\n')});S.dirty=false;await refreshAll(true);ren();msg('VLANs updated');}
  catch(err){msg(err.message);}
}
async function saveQos(e){
  e.preventDefault();const f=e.target;
  try{msg('Configuring tc shaper...');await postCtl({action:'qos',enabled:f.enabled.checked?'1':'0',down_kbps:f.down_kbps.value||'0',up_kbps:f.up_kbps.value||'0'});S.dirty=false;await refreshAll(true);ren();msg('QoS updated');}
  catch(err){msg(err.message);}
}
async function saveDdns(e,now){
  if(e)e.preventDefault();
  try{
    msg(now?'Running DDNS update...':'Saving DDNS...');
    const j=await postCtl({action:'ddns',enabled:$('dd_en').checked?'1':'0',provider:$('dd_pv').value,hostname:$('dd_hn').value.trim(),username:$('dd_un').value.trim(),password:$('dd_pw').value,token:$('dd_tk').value.trim(),custom_url:$('dd_cu').value.trim(),interval:$('dd_iv').value||'600',test_now:now?'1':'0'});
    S.dirty=false;await refreshAll(true);ren();msg(now?('DDNS: '+(j.ddns_status||'done')):'DDNS saved');
  }catch(err){msg(err.message);}
}

function pfRowsHtml(){return S.pfList.length?S.pfList.map((r,i)=>`<tr><td>${esc(r.name)}</td><td class="m">${esc(r.proto)}</td><td class="m">${esc(r.s+(r.e!==r.s?'-'+r.e:''))}</td><td class="m">${esc(r.ip+(Number(r.intp)>0?':'+r.intp:''))}</td><td><input class="w0" type="checkbox"${r.en?' checked':''} onchange="S.pfList[${i}].en=this.checked;S.dirty=true"></td><td><button type="button" class="t d s" onclick="delPf(${i})">Del</button></td></tr>`).join(''):'<tr><td colspan="6" class="sub">No port forwarding rules configured.</td></tr>';}
function updPfTable(){if($('pf_tb'))$('pf_tb').innerHTML=pfRowsHtml();if($('pf_cnt'))$('pf_cnt').textContent=S.pfList.length;}
function pFirewall(){
  const rt=(S.ex&&S.ex.router)||{};
  const pfRows=pfRowsHtml();
  return `<div class="p"><h2>Router Mode &amp; WAN Uplink<span class="u${rt.has_nat?'':' w'}">${rt.has_nat?('NAT Active ('+(Number(rt.conntrack_count)||0)+' ct)'):(rt.mode==='bridge'||!rt.mode?'Bridge Mode':'Kernel NAT Inactive')}</span></h2><form onsubmit="saveRouterMode(event)"><div class="f">
    <label>Router Architecture</label><select name="mode" id="frmode" onchange="togFw()">${opt([['bridge','Bridge / AP-STA (Stock L2)'],['router','Wireless Router (eth0 WAN -> wlan0 LAN NAT)'],['wisp','WISP Client Router (wlan0 WAN -> eth0 LAN NAT)']],rt.mode||'bridge')}</select>
    <label class="fw-w">WAN Protocol</label><select class="fw-w" name="wan_proto" id="fwproto" onchange="togFw()">${opt([['dhcp','Automatic - DHCP Client'],['static','Static IPv4']],rt.wan_proto||'dhcp')}</select>
    <label class="fw-ws">WAN IPv4</label><input class="fw-ws" name="wan_ip" value="${esc(rt.wan_ip||'')}" placeholder="e.g. 192.168.100.2">
    <label class="fw-ws">WAN Subnet Mask</label><input class="fw-ws" name="wan_mask" value="${esc(rt.wan_mask||'255.255.255.0')}">
    <label class="fw-ws">WAN Gateway</label><input class="fw-ws" name="wan_gw" value="${esc(rt.wan_gw||'')}" placeholder="Upstream gateway">
    <label class="fw-w">WAN DNS 1 / 2</label><div class="r fw-w"><input name="wan_dns1" value="${esc(rt.wan_dns1||'1.1.1.1')}"><input name="wan_dns2" value="${esc(rt.wan_dns2||'8.8.8.8')}"></div>
    <label class="fw-w">WAN MTU</label><input class="fw-w" name="wan_mtu" type="number" min="576" max="1500" value="${esc(rt.wan_mtu||'1500')}">
    ${rt.mode&&rt.mode!=='bridge'?`<label>Live WAN Status</label><div class="r"><code class="m">${esc((rt.live_wan_ip||'Pending')+' GW:'+(rt.live_wan_gw||'-'))}</code>${rt.wan_proto!=='static'?`<button type="button" class="t s" onclick="wanAct('renew')">Renew</button><button type="button" class="t s" onclick="wanAct('release')">Release</button>`:''}</div>`:''}
  </div><div class="z"><button class="t p">Apply Router &amp; WAN Mode</button></div></form></div>

  <div class="p"><h2>SPI Firewall, DMZ &amp; Port Forwarding (<span id="pf_cnt">${S.pfList.length}</span>/32)<span class="sub">${rt.mode==='bridge'||!rt.mode?'Rules activate in Router or WISP mode':'Active on '+esc(rt.wan_if||'WAN')}</span></h2><form onsubmit="saveFirewall(event)"><div class="f">
    <label>SPI &amp; TCPMSS</label><div class="r"><label class="c"><input type="checkbox" name="spi"${rt.spi!=='0'?' checked':''}>Enable SPI Firewall</label><label class="c"><input type="checkbox" name="tcpmss"${rt.tcpmss!=='0'?' checked':''}>TCPMSS PMTU Clamp</label></div>
    <label>WAN Inbound Access</label><div class="r"><label class="c"><input type="checkbox" name="wan_ping"${rt.wan_ping==='1'?' checked':''}>Allow WAN Ping</label><label class="c"><input type="checkbox" name="wan_mgmt"${rt.wan_mgmt==='1'?' checked':''}>Allow WAN WebUI (80)</label><label class="c"><input type="checkbox" name="wan_ssh"${rt.wan_ssh==='1'?' checked':''}>Allow WAN SSH (22)</label></div>
    <label>DMZ Host IPv4</label><input name="dmz_ip" value="${esc(rt.dmz_ip||'')}" placeholder="Optional LAN IPv4 (blank = off)">
  </div>
  <h2 style="margin-top:8px">Port Forwarding Rules (DNAT)</h2>
  <table><thead><tr><th>Name</th><th>Proto</th><th>Ext Port(s)</th><th>LAN Target</th><th>On</th><th></th></tr></thead><tbody id="pf_tb">${pfRows}</tbody></table>
  <div class="r" style="margin-top:6px"><input id="pf_nm" placeholder="Name (e.g. web)" maxlength="24"><select id="pf_pr" style="max-width:85px">${opt([['tcp','TCP'],['udp','UDP'],['both','TCP+UDP']],'tcp')}</select><input id="pf_s" type="number" min="1" max="65535" placeholder="Ext Start"><input id="pf_e" type="number" min="1" max="65535" placeholder="Ext End"><input id="pf_ip" placeholder="LAN IPv4"><input id="pf_in" type="number" min="0" max="65535" placeholder="Int Port (0=same)"><button type="button" class="t" onclick="addPf()">+ Add</button></div>
  <div class="z"><button class="t p">Save &amp; Apply Firewall + NAT Rules</button></div></form></div>`;
}
function togFw(){
  const m=$('frmode')?.value||'bridge',wp=$('fwproto')?.value||'dhcp',on=(m!=='bridge');
  document.querySelectorAll('.fw-w').forEach(x=>x.style.display=on?'':'none');
  document.querySelectorAll('.fw-ws').forEach(x=>x.style.display=(on&&wp==='static')?'':'none');
}
async function saveRouterMode(e){
  e.preventDefault();const f=e.target,m=f.mode.value,wp=f.wan_proto.value;
  const wip=f.wan_ip.value.trim(),wmk=f.wan_mask.value.trim(),wgw=f.wan_gw.value.trim();
  const wd1=f.wan_dns1.value.trim(),wd2=f.wan_dns2.value.trim(),mtu=f.wan_mtu.value||'1500';
  if(m!=='bridge'&&wp==='static'&&(!isIp(wip)||!isMask(wmk)||(wgw&&!isIp(wgw))))return msg('Invalid Static WAN IP/Mask/GW');
  if((wd1&&!isIp(wd1))||(wd2&&!isIp(wd2)))return msg('Invalid WAN DNS IP');
  const targetNt=(m==='wisp')?'0':'2',curNt=(S.cf.network_type==='0')?'0':'2';
  if(m!=='bridge'&&targetNt!==curNt&&!confirm('Switching AP <-> Station requires rebooting WAP610N (~40s). Continue?'))return;
  try{
    showModal('Router & WAN Mode','Applying network topology...',20,'Please wait...');
    const j=await postCtl({action:'router_mode',mode:m,wan_proto:wp,wan_ip:wip,wan_mask:wmk,wan_gw:wgw,wan_dns1:wd1,wan_dns2:wd2,wan_mtu:mtu});
    S.dirty=false;
    if(j.reboot){waitBusy('Rebooting into '+m.toUpperCase()+' Mode',42);}
    else{
      hideModal();await refreshAll(true);ren();msg('Router mode applied');
      if(m!=='bridge'&&wp==='dhcp'){setTimeout(()=>{if(P[T][2]==='firewall'&&!isBusyEdit())refreshAll(true).then(()=>{if(P[T][2]==='firewall'&&!isBusyEdit())ren();});},3500);}
    }
  }catch(err){hideModal();msg(err.message);}
}
function delPf(i){S.pfList.splice(i,1);S.dirty=true;updPfTable();}
function addPf(){
  const name=$('pf_nm').value.trim()||'rule',proto=$('pf_pr').value,s=Number($('pf_s').value),eVal=$('pf_e').value.trim(),e=eVal?Number(eVal):s,ip=$('pf_ip').value.trim(),intp=Number($('pf_in').value||'0');
  if(!isHost(name))return msg('Invalid rule name');
  if(isNaN(s)||s<1||s>65535||isNaN(e)||e<s||e>65535)return msg('Invalid external port range');
  if(!isIp(ip))return msg('Invalid LAN IPv4');
  if(isNaN(intp)||intp<0||intp>65535)return msg('Invalid internal port');
  if(S.pfList.length>=32)return msg('Max 32 port forward rules');
  S.pfList.push({name,proto,s:String(s),e:String(e),ip,intp:String(intp),en:true});S.dirty=true;
  $('pf_nm').value='';$('pf_s').value='';$('pf_e').value='';$('pf_ip').value='';$('pf_in').value='';
  updPfTable();
}
async function saveFirewall(e){
  e.preventDefault();const f=e.target,dmz=f.dmz_ip.value.trim();
  if(dmz&&!isIp(dmz))return msg('Invalid DMZ IPv4');
  try{
    msg('Applying SPI firewall & NAT rules...');
    await postCtl({
      action:'firewall',spi:f.spi.checked?'1':'0',tcpmss:f.tcpmss.checked?'1':'0',
      wan_ping:f.wan_ping.checked?'1':'0',wan_mgmt:f.wan_mgmt.checked?'1':'0',wan_ssh:f.wan_ssh.checked?'1':'0',
      dmz_ip:dmz,portfwd:S.pfList.map(r=>`${r.name}|${r.proto}|${r.s}|${r.e}|${r.ip}|${r.intp}|${r.en?1:0}`).join('\n')
    });
    S.dirty=false;await refreshAll(true);ren();msg('Firewall & port forwarding applied');
  }catch(err){msg(err.message);}
}
