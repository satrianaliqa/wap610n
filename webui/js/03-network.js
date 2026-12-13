function slRowsHtml(){return S.slList.length?S.slList.map((x,i)=>`<tr><td class="m">${esc(x.mac)}</td><td class="m">${esc(x.ip)}</td><td>${esc(x.host||'-')}</td><td class="r"><button type="button" class="t s" onclick="sendWol('${esc(x.mac)}')">WoL</button><button type="button" class="t d s" onclick="delSl(${i})">Del</button></td></tr>`).join(''):'<tr><td colspan="4" class="sub">No static DHCP reservations.</td></tr>';}
function updSlTable(){if($('sl_tb'))$('sl_tb').innerHTML=slRowsHtml();if($('sl_cnt'))$('sl_cnt').textContent=S.slList.length;}
function pNetwork(){
  const cf=S.cf,ex=S.ex||{},rt=ex.router||{},dh=ex.dhcp||{},al=dh.active_leases||[];
  const isNat=(rt.mode==='router'||rt.mode==='wisp'),ipm=isNat?'1':(cf.ip_config_method||'1'),isDhcpCli=(ipm==='0');
  const slRows=slRowsHtml();
  const alRows=al.length?al.map(x=>`<tr><td class="m">${esc(x.mac)}</td><td class="m">${esc(x.ip)}</td><td class="m">${esc(x.expires)}</td><td><button type="button" class="t s" onclick="addSlPreset('${esc(x.mac)}','${esc(x.ip)}')">+ Static</button></td></tr>`).join(''):'<tr><td colspan="4" class="sub">No dynamic leases issued.</td></tr>';
  return `<div class="p"><h2>Bridge &amp; IP Setup (br0)${isNat?'<span class="sub">Router/WISP LAN requires Static IP</span>':''}</h2><form id="fnet" onsubmit="saveNet(event)"><div class="f">
    <label>IP Configuration</label><select name="ipConfigMethod" id="nipcfg"${isNat?' disabled':''} onchange="togNet(this.value)">${opt([['1','Static IP'],['0','Automatic - DHCP Client']],ipm)}</select>
    <label>Hostname</label><input name="hostName" id="nhost" maxlength="32" value="${esc(cf.hostname||'WAP610N')}" required>
    <label class="nst">Bridge IPv4</label><input class="nst" name="lanIP" id="nip" value="${esc(cf.ip_lan||'192.168.1.1')}">
    <label class="nst">Subnet Mask</label><input class="nst" name="lanSubnet" id="nmask" value="${esc(cf.subnet_lan||'255.255.255.0')}">
    ${isNat?'':`<label class="nst">Default Gateway</label><input class="nst" name="gateway" id="ngw" value="${esc((cf.default_gw&&cf.default_gw!=='0.0.0.0')?cf.default_gw:'')}" placeholder="Optional">`}
    <label>Primary DNS</label><input name="priDns" id="nd1" value="${esc(cf.dns1||'1.1.1.1')}">
    <label>Secondary DNS</label><input name="secDns" id="nd2" value="${esc(cf.dns2||'8.8.8.8')}">
    <label>Language</label><select name="langSelection">${opt([['EN','English']],cf.language||'EN')}</select>
  </div><div class="z"><button class="t p">Save Network</button></div></form></div>

  <div class="p"><h2>DHCP Server (udhcpd) &amp; Static Leases<span class="u${dh.running?'':' w'}">${dh.running?'Running':'Stopped'}</span></h2><form id="fdhcp" onsubmit="saveDhcp(event)"><div class="f">
    <label>DHCP Server</label><label class="c"><input type="checkbox" name="enabled"${dh.enabled==='1'&&!isDhcpCli?' checked':''}${isDhcpCli?' disabled':''}>Enable udhcpd on br0${isDhcpCli?' (Static IP mode required)':''}</label>
    <label>IP Pool Range</label><div class="r"><input name="start" value="${esc(dh.start||'192.168.1.10')}" placeholder="Start IP"><input name="end" value="${esc(dh.end||'192.168.1.20')}" placeholder="End IP"></div>
    <label>Subnet / Lease (s)</label><div class="r"><input name="subnet" value="${esc(dh.subnet||'255.255.255.0')}"><input name="lease_time" type="number" min="60" max="2592000" value="${esc(dh.lease_time||'864000')}"></div>
    <label>Domain / DNS 1,2</label><div class="r"><input name="domain" value="${esc(dh.domain||'Local')}" placeholder="Domain"><input name="dns1" value="${esc(dh.dns1||'1.1.1.1')}"><input name="dns2" value="${esc(dh.dns2||'8.8.8.8')}"></div>
  </div>
  <h2 style="margin-top:8px">Static DHCP Reservations (<span id="sl_cnt">${S.slList.length}</span>/32)</h2>
  <table><thead><tr><th>MAC Address</th><th>Reserved IPv4</th><th>Note</th><th></th></tr></thead><tbody id="sl_tb">${slRows}</tbody></table>
  <div class="r" style="margin-top:6px"><input id="sl_mac" placeholder="aa:bb:cc:dd:ee:ff"><input id="sl_ip" placeholder="192.168.1.50"><input id="sl_host" placeholder="device-name"><button type="button" class="t" onclick="addSl()">+ Add</button></div>
  <div class="z"><button class="t p">Save DHCP &amp; Static Leases</button></div></form></div>

  <div class="p"><h2>Active DHCP Leases<button class="t s" onclick="refreshAll(false).then(ren)">Refresh</button></h2><table><thead><tr><th>MAC Address</th><th>IPv4</th><th>Expires In</th><th>Action</th></tr></thead><tbody>${alRows}</tbody></table></div>`;
}
function togNet(v){document.querySelectorAll('#fnet .nst').forEach(el=>{el.style.display=(v==='1')?'':'none';});}
function saveNet(e){
  e.preventDefault();
  const f=e.target,rt=(S.ex&&S.ex.router)||{},isNat=(rt.mode==='router'||rt.mode==='wisp'),m=isNat?'1':f.ipConfigMethod.value,hn=f.hostName.value.trim(),ip=f.lanIP.value.trim(),mk=f.lanSubnet.value.trim(),gw=(!isNat&&f.gateway)?f.gateway.value.trim():'',d1=f.priDns.value.trim(),d2=f.secDns.value.trim();
  if(!/^[A-Za-z0-9-]{1,32}$/.test(hn))return msg('Hostname must be 1-32 letters, numbers, or hyphens');
  if(m==='1'){if(!isIp(ip)||!isMask(mk))return msg('Invalid Bridge IPv4 or Mask');if(!isNat&&gw&&(!isIp(gw)||!sameSub(ip,gw,mk)))return msg('Gateway must match subnet');}
  if((d1&&!isIp(d1))||(d2&&!isIp(d2)))return msg('Invalid DNS IP');
  const newUrl=(m==='1'&&ip!==location.hostname)?`http://${ip}/index.html`:null;
  const params={ipConfigMethod:m,hostName:hn,priDns:d1,secDns:d2,langSelection:f.langSelection.value};
  if(m==='1'){params.lanIP=ip;params.lanSubnet=mk;params.gateway=isNat?ip:gw;}
  applyGoForm('/goform/networkBasic',params,'Applying Network Settings',15,newUrl);
}
function delSl(i){S.slList.splice(i,1);S.dirty=true;updSlTable();}
function addSl(){
  const mac=$('sl_mac').value.trim().toLowerCase(),ip=$('sl_ip').value.trim(),host=$('sl_host').value.trim();
  if(!isMac(mac))return msg('Invalid MAC format');
  if(!isIp(ip))return msg('Invalid IPv4');
  if(host&&!isHost(host))return msg('Invalid hostname');
  if(S.slList.some(x=>x.mac===mac))return msg('MAC already reserved');
  if(S.slList.length>=32)return msg('Max 32 static leases');
  S.slList.push({mac,ip,host});S.dirty=true;
  $('sl_mac').value='';$('sl_ip').value='';$('sl_host').value='';
  updSlTable();
}
function addSlPreset(mac,ip){const lm=mac.toLowerCase();if(!S.slList.some(x=>x.mac===lm)){S.slList.push({mac:lm,ip,host:''});S.dirty=true;updSlTable();}}
async function saveDhcp(e){
  e.preventDefault();
  const f=e.target,rt=(S.ex&&S.ex.router)||{},isNat=(rt.mode==='router'||rt.mode==='wisp');
  if(!isNat&&S.cf.ip_config_method==='0'&&f.enabled.checked)return msg('Switch Bridge IP to Static IP before enabling DHCP server');
  const start=f.start.value.trim(),end=f.end.value.trim(),subnet=f.subnet.value.trim(),dns1=f.dns1.value.trim(),dns2=f.dns2.value.trim();
  if(!isIp(start)||!isIp(end)||!isMask(subnet))return msg('Invalid DHCP pool IP/subnet');
  if((dns1&&!isIp(dns1))||(dns2&&!isIp(dns2)))return msg('Invalid DNS IP');
  try{
    msg('Updating DHCP server...');
    await postCtl({
      action:'dhcp_server',enabled:f.enabled.checked?'1':'0',start,end,subnet,
      lease_time:f.lease_time.value,domain:f.domain.value.trim()||'Local',dns1,dns2,
      static_leases:S.slList.map(x=>`${x.mac}|${x.ip}|${x.host}`).join('\n')
    });
    S.dirty=false;await refreshAll(true);ren();msg('DHCP server updated');
  }catch(err){msg(err.message);}
}
