function cwOpts(maxE){const r=[];for(let i=2;i<=maxE;i++)r.push([String(i),String((1<<i)-1)]);return r;}
function fillChannels(){
  const b=$('wband'),ch=$('wch'),ul=$('wul'),bw=$('wbw');
  if(!b||!ch)return;
  const is5=(b.value==='0'),base=is5?CH5:CH2;
  let cur=ch.dataset.cur!=null?ch.dataset.cur:(ch.value||'0');
  delete ch.dataset.cur;
  const curN=Number(cur);
  if(cur&&cur!=='0'&&((is5&&curN<=14)||(!is5&&curN>14)))cur='0';
  const list=(cur&&cur!=='0'&&!base.some(x=>x[0]===cur))?[...base,[cur,'Ch '+cur]]:base;
  ch.innerHTML=opt(list,cur);
  if(ul&&bw)ul.disabled=(bw.value!=='1');
}
function togSec(){
  const sm=$('wsec')?.value||'1';
  document.querySelectorAll('.s-wep').forEach(x=>x.style.display=(sm==='2')?'':'none');
  document.querySelectorAll('.s-wpa').forEach(x=>x.style.display=(sm==='3')?'':'none');
  document.querySelectorAll('.s-ent').forEach(x=>x.style.display=(sm==='4')?'':'none');
}
function aclRowsHtml(){return S.aclList.length?S.aclList.map((m,i)=>`<tr><td class="m">${esc(m)}</td><td><button type="button" class="t d s" onclick="delAcl(${i})">Del</button></td></tr>`).join(''):'<tr><td colspan="2" class="sub">No MAC filter entries.</td></tr>';}
function updAclTable(){if($('acl_tb'))$('acl_tb').innerHTML=aclRowsHtml();if($('acl_cnt'))$('acl_cnt').textContent=S.aclList.length;}
function pWireless(){
  const cf=S.cf,ex=S.ex,acl=ex.acl||{},rf=ex.rf||{},isSta=(cf.network_type==='0'),band=(cf.frequency_band==='0'?'0':'1');
  const liveCtry=cf.live_country||cf.country||'US';
  const countries=[['US','US'],['SG','SG'],['ID','ID'],['DE','DE (Europe)'],['GB','GB'],['IT','IT'],['NL','NL'],['JP','JP'],['CA','CA'],['AU','AU'],['CN','CN'],['TW','TW']];
  if(liveCtry&&!countries.some(x=>x[0]===liveCtry))countries.push([liveCtry,liveCtry]);
  const chList=(band==='0')?CH5:CH2,wmmCur=(S.wm&&S.wm.current_wmm)?S.wm.current_wmm:'0',wmmKey=['AC_BK','AC_BE','AC_VI','AC_VO'][Number(wmmCur)||0]||'AC_BK',ac=(S.wm&&S.wm.ac&&S.wm.ac[wmmKey])||{},cws=cwOpts(10);
  const aclRows=aclRowsHtml();
  const clOpts=S.cl.map(c=>`<option value="${esc(c.mac)}">${esc(c.mac)} (${esc(c.ip||c.iface)})</option>`).join('');
  return `<div class="p"><h2>Radio &amp; Wireless Security</h2><form id="fwl" onsubmit="saveWireless(event)"><div class="f">
    <label>Frequency Band</label><select name="frequencyBand" id="wband" onchange="fillChannels()">${opt([['1','2.4 GHz (802.11b/g/n)'],['0','5 GHz (802.11a/n)']],band)}</select>
    <label>Network Name (SSID)</label><input name="submit_ESSID" id="wssid" maxlength="32" value="${esc(cf.essid||'linksys')}" required>
    <label>Channel</label><div class="r"><select name="channel" id="wch" data-cur="${esc(cf.channel||'0')}">${opt(chList,cf.channel||'0')}</select><span class="u">Active: Ch ${esc(cf.live_channel||cf.channel||'Auto')}</span></div>
    <label>Channel Width</label><div class="r"><select name="channelBounding" id="wbw" onchange="fillChannels()">${opt([['0','20 MHz'],['1','40 MHz (20/40)']],cf.channel_bonding||'0')}</select><select name="upperLower" id="wul">${opt([['0','Lower Sideband'],['1','Upper Sideband']],cf.upper_lower||'0')}</select></div>
    <label>Country Region</label><div class="r"><select name="country">${opt(countries,liveCtry)}</select><span class="u">Driver: ${esc(cf.live_country||cf.country||'-')}</span></div>
    ${isSta?`<label>Target BSSID</label><input name="BSSID" id="wbssid" placeholder="Optional AA:BB:CC:DD:EE:FF" value="${esc(cf.bssid||'')}">`:''}
    <label>Security Mode</label><select name="securityMode" id="wsec" onchange="togSec()">${opt([['1','Open / Disabled'],['2','WEP'],['3','WPA / WPA2 Personal'],['4','WPA / WPA2 Enterprise']],cf.security_mode||'1')}</select>
    <label class="s-wpa">WPA Version</label><select class="s-wpa" name="WPAPersonalMode">${opt([['2','WPA2-Personal'],['3','WPA/WPA2 Mixed'],['1','WPA-Personal']],cf.wpa_pers_mode||'2')}</select>
    <label class="s-wpa">Encryption</label><select class="s-wpa" name="WPAPersonalEncryption">${opt([['1','AES'],['2','TKIP or AES'],['0','TKIP']],cf.wpa_pers_enc||'1')}</select>
    <label class="s-wpa">Passphrase</label><div class="r s-wpa"><input type="password" id="wpsk" name="WPAPSK" maxlength="64" value="${esc(cf.wpa_psk||'')}"><button type="button" class="t s" onclick="const e=$('wpsk');e.type=e.type==='password'?'text':'password'">Show</button></div>
    <label class="s-wep">WEP Key Length</label><select class="s-wep" name="WEPKeyLength">${opt([['64','64-bit (10 hex)'],['128','128-bit (26 hex)']],cf.wep_key_len||'64')}</select>
    <label class="s-wep">WEP Auth / Tx</label><div class="r s-wep"><select name="WEPAuth">${opt([['3','Auto'],['1','Open'],['2','Shared']],cf.wep_auth||'3')}</select><select name="defaultWEPKey">${opt([['0','Key 1'],['1','Key 2'],['2','Key 3'],['3','Key 4']],cf.wep_tx_idx||'0')}</select></div>
    <label class="s-wep">WEP Key 1</label><input class="s-wep" name="WEPKey0" maxlength="32" value="${esc((cf.wep_key0||'').replace(/^0[xX]/,''))}">
    <label class="s-wep">WEP Key 2</label><input class="s-wep" name="WEPKey1" maxlength="32" value="${esc((cf.wep_key1||'').replace(/^0[xX]/,''))}">
    <label class="s-wep">WEP Key 3</label><input class="s-wep" name="WEPKey2" maxlength="32" value="${esc((cf.wep_key2||'').replace(/^0[xX]/,''))}">
    <label class="s-wep">WEP Key 4</label><input class="s-wep" name="WEPKey3" maxlength="32" value="${esc((cf.wep_key3||'').replace(/^0[xX]/,''))}">
    <label class="s-ent">Enterprise / Enc</label><div class="r s-ent"><select name="WPAEnterpriseMode">${opt([['2','WPA2'],['3','Mixed'],['1','WPA']],cf.wpa_ent_mode||'2')}</select><select name="WPAEnterpriseEncryption">${opt([['1','AES'],['2','TKIP/AES'],['0','TKIP']],cf.wpa_ent_enc||'1')}</select></div>
    <label class="s-ent">RADIUS IP / Port</label><div class="r s-ent"><input name="WPARadiusIP" value="${esc(cf.wpa_rad_ip||'')}"><input name="WPARadiusPort" type="number" min="1" max="65535" value="${esc(cf.wpa_rad_port||'1812')}"></div>
    <label class="s-ent">RADIUS Secret</label><input class="s-ent" type="password" name="WPARadiusKey" maxlength="63" value="${esc(cf.wpa_rad_key||'')}">
    <label class="s-ent">Rekey Interval (s)</label><input class="s-ent" name="RadiusReKeyInterval" type="number" min="0" max="86400" value="${esc(cf.wpa_rad_rekey||'0')}">
  </div><div class="z"><button class="t p">Save Radio &amp; Security</button></div></form></div>

  <div class="p"><h2>Advanced Wireless</h2><form id="fadv" onsubmit="saveAdv(event)"><div class="f">
    <label>TX Power</label><select name="PowerSelection">${opt([['0','100%'],['-3','50%'],['-6','25%'],['-9','12%']],cf.tx_power||'0')}</select>
    <label>LDPC Coding</label><select name="AdvancedCoding">${opt([['1','Enabled'],['0','Disabled']],cf.ldpc||'1')}</select>
    <label>ERP / 11n Prot</label><div class="r"><select name="ERPProtectionType">${opt([['0','None'],['1','RTS/CTS'],['2','CTS2Self']],cf.erp_prot||'1')}</select><select name="ProtectionType">${opt([['0','11n None'],['1','11n RTS/CTS'],['2','11n CTS2Self']],cf.n_prot||'1')}</select></div>
    <label>QoS Class Map</label><select name="Use11QMap">${opt([['0','802.1D'],['1','802.1Q']],cf.use_11q_map||'0')}</select>
    ${isSta?`<label>Ethernet Re-Link</label><select name="EthDownUp">${opt([['0','No'],['1','Yes']],cf.eth_down_up||'0')}</select>`:`
    <label>AP Options</label><div class="r"><label class="c"><input type="checkbox" name="HiddenSSID"${cf.hidden_ssid==='1'?' checked':''}>Hidden SSID</label><label class="c"><input type="checkbox" name="APforwarding"${cf.ap_forwarding!=='0'?' checked':''}>AP Forwarding</label><label class="c"><input type="checkbox" name="OverlappingBSSProtection"${cf.obss_prot!=='0'?' checked':''}>OBSS</label><label class="c"><input type="checkbox" name="ReliableMulticast"${cf.reliable_mcast!=='0'?' checked':''}>Rel. Mcast</label><label class="c"><input type="checkbox" name="RadarDetect"${cf.radar_detect==='1'?' checked':''}>DFS Radar</label></div>
    <label>AOCS Restricted</label><input name="AocsRestrictCh" value="${esc(cf.aocs_restrict_ch||'None')}">`}
  </div><div class="z"><button class="t p">Save Advanced</button></div></form></div>

  <div class="p"><h2>Deep RF Driver Tuning (mtlk.ko live)<span class="sub">Direct kernel driver parameters</span></h2><form onsubmit="saveRf(event)"><div class="f">
    <label>Max Clients / Keepalive</label><div class="r"><input name="max_conn" type="number" min="1" max="32" value="${esc(rf.max_conn||'16')}" title="MaxConnections (1-32)"><input name="sta_ka_to" type="number" min="5000" max="600000" value="${esc(rf.sta_ka_to||'60000')}" title="STA Keepalive Timeout (ms)"></div>
    <label>Beacon / DTIM / RTS</label><div class="r"><input name="beacon" type="number" min="20" max="1000" value="${esc(rf.beacon||'100')}" title="Beacon Interval (ms)"><input name="dtim" type="number" min="1" max="255" value="${esc(rf.dtim||'5')}" title="DTIM Period"><input name="rts" type="number" min="256" max="2346" value="${esc(rf.rts||'1600')}" title="RTS Threshold"></div>
    <label>PHY Capabilities</label><div class="r"><label class="c"><input type="checkbox" name="short_preamble"${rf.short_preamble==='1'?' checked':''}>Short Preamble</label><label class="c"><input type="checkbox" name="short_slot"${rf.short_slot==='1'?' checked':''}>Short Slot</label><label class="c"><input type="checkbox" name="stbc"${rf.stbc==='1'?' checked':''}>STBC</label><label class="c"><input type="checkbox" name="short_gi"${rf.short_gi==='1'?' checked':''}>Short GI (400ns)</label></div>
  </div><div class="z"><button class="t p">Apply RF Tuning</button></div></form></div>

  <div class="p"><h2>Wireless MAC Filter (Hardware ACL)<span class="sub"><span id="acl_cnt">${S.aclList.length}</span>/32 MACs</span></h2><form onsubmit="saveAcl(event)"><div class="f">
    <label>Filter Policy</label><select id="acl_mode">${opt([['0','Disabled (Allow All)'],['1','Allow List (Whitelist Only)'],['2','Block List (Blacklist)']],acl.mode||'0')}</select>
  </div><table style="margin-top:6px"><thead><tr><th>MAC Address</th><th></th></tr></thead><tbody id="acl_tb">${aclRows}</tbody></table>
  <div class="r" style="margin-top:6px"><input id="acl_new" placeholder="AA:BB:CC:DD:EE:FF">${clOpts?`<select id="acl_pick" onchange="if(this.value)$('acl_new').value=this.value"><option value="">Pick client...</option>${clOpts}</select>`:''}<button type="button" class="t" onclick="addAcl()">+ Add</button></div>
  <div class="z"><button class="t p">Apply MAC Filter</button></div></form></div>

  <div class="p"><h2>Wi-Fi Protected Setup (WPS)<span class="sub">PIN: <code>${esc(cf.wps_pin||'N/A')}</code></span></h2><div class="r" style="justify-content:space-between"><span class="sub">Pair wireless clients/bridges via PBC or Device PIN.</span><div class="r"><button class="t p" onclick="startWps('getPBC')">Start PBC</button><button class="t" onclick="startWps('getPin')">Start PIN</button></div></div></div>

  <div class="p"><details ontoggle="if(this.open)loadWmm()"><summary>WMM&reg; QoS Parameters (Advanced)</summary><form id="fwmm" style="margin-top:8px" onsubmit="saveWmm(event)"><div class="f">
    <label>Access Category</label><select name="accessMode" id="wmmac" onchange="this.dataset.userSet='1';fillWmmCat(this.value)">${opt([['0','Background (AC_BK)'],['1','Best Effort (AC_BE)'],['2','Video (AC_VI)'],['3','Voice (AC_VO)']],wmmCur)}</select>
    <label>STA / AP Aggr</label><div class="r"><select name="AC_BK_UseAggregation" id="wm_ua">${opt([['0','Use Aggr: No'],['1','Use Aggr: Yes']],ac.UseAggregation||'0')}</select><select name="AC_BK_AcceptAggregation" id="wm_aa">${opt([['0','Accept: No'],['1','Accept: Yes']],ac.AcceptAggregation||'1')}</select></div>
    <label>Packets / Bytes</label><div class="r"><input id="wm_mp" name="AC_BK_MaxNumOfPackets" type="number" value="${esc(ac.MaxNumOfPackets||'7')}"><input id="wm_mb" name="AC_BK_MaxNumOfBytes" type="number" value="${esc(ac.MaxNumOfBytes||'12000')}"></div>
    <label>Timeout / Min Pkt</label><div class="r"><input id="wm_ti" name="AC_BK_TimeoutInterval" type="number" value="${esc(ac.TimeoutInterval||'3')}"><input id="wm_ms" name="AC_BK_MinSizeOfPacketInAggr" type="number" value="${esc(ac.MinSizeOfPacketInAggr||'10')}"></div>
    <label>ADDBA / Window</label><div class="r"><input id="wm_ad" name="AC_BK_ADDBATimeout" type="number" value="${esc(ac.ADDBATimeout||'0')}"><input id="wm_aw" name="AC_BK_AggregationWindowSize" type="number" value="${esc(ac.AggregationWindowSize||'64')}"></div>
    <label>STA CWmin / CWmax</label><div class="r"><select id="wm_smin" name="selectCWMinSTA">${opt(cws,ac.CWmin||'4')}</select><select id="wm_smax" name="selectCWMaxSTA">${opt(cws,ac.CWmax||'10')}</select></div>
    <label>STA AIFSN / TXOP</label><div class="r"><input id="wm_sai" name="AC_BK_AIFSN" type="number" value="${esc(ac.AIFSN||'7')}"><input id="wm_stx" name="AC_BK_TXOP" type="number" value="${esc(ac.TXOP||'0')}"></div>
    <label>AP CWmin / CWmax</label><div class="r"><select id="wm_amin" name="selectCWMinAP">${opt(cws,ac.CWmin_AP||'4')}</select><select id="wm_amax" name="selectCWMaxAP">${opt(cws,ac.CWmax_AP||'10')}</select></div>
    <label>AP AIFSN / TXOP</label><div class="r"><input id="wm_aai" name="AC_BK_AIFSN_AP" type="number" value="${esc(ac.AIFSN_AP||'7')}"><input id="wm_atx" name="AC_BK_TXOP_AP" type="number" value="${esc(ac.TXOP_AP||'0')}"></div>
  </div><div class="z"><button class="t p">Save WMM</button></div></form></details></div>`;
}

function saveWireless(e){
  e.preventDefault();
  const f=e.target,cf=S.cf,sm=f.securityMode.value,ssid=f.submit_ESSID.value;
  if(!ssid||ssid.length>32)return msg('SSID must be 1-32 chars');
  const wepIdx=parseInt(f.defaultWEPKey.value,10)||0;
  const wepKeys=[0,1,2,3].map(i=>f['WEPKey'+i]?f['WEPKey'+i].value.trim().replace(/^0[xX]/,''):'');
  if(sm==='3'){const psk=f.WPAPSK.value;if(!(psk.length>=8&&psk.length<=63)&&!/^[0-9A-Fa-f]{64}$/.test(psk))return msg('WPA Passphrase must be 8-63 chars or 64 hex');}
  else if(sm==='2'){const kl=f.WEPKeyLength.value,isValidWep=k=>(kl==='128')?(/^[0-9A-Fa-f]{26}$/.test(k)||k.length===13):(/^[0-9A-Fa-f]{10}$/.test(k)||k.length===5);if(!isValidWep(wepKeys[wepIdx]))return msg('Invalid WEP Key '+(wepIdx+1));for(let i=0;i<4;i++){if(wepKeys[i]&&!isValidWep(wepKeys[i]))return msg('Invalid WEP Key '+(i+1));}}
  else if(sm==='4'&&!isIp(f.WPARadiusIP.value.trim()))return msg('Invalid RADIUS IP');
  const params={
    nowMode:cf.network_type==='0'?'stationMode':'apMode',submit_ESSID:ssid,frequencyBand:f.frequencyBand.value,country:f.country.value,
    channel:f.channel.value,channelBounding:f.channelBounding.value,upperLower:f.upperLower.value,securityMode:sm
  };
  if(sm==='3'){
    params.WPAPersonalMode=f.WPAPersonalMode.value;params.WPAPersonalEncryption=f.WPAPersonalEncryption.value;params.WPAPSK=f.WPAPSK.value;
  }else if(sm==='2'){
    params.WEPKeyLength=f.WEPKeyLength.value;params.WEPAuth=f.WEPAuth.value;params.defaultWEPKey=String(wepIdx);params.WEPKey0=wepKeys[0];params.WEPKey1=wepKeys[1];params.WEPKey2=wepKeys[2];params.WEPKey3=wepKeys[3];
  }else if(sm==='4'){
    params.WPAEnterpriseMode=f.WPAEnterpriseMode.value;params.WPAEnterpriseEncryption=f.WPAEnterpriseEncryption.value;
    params.WPARadiusIP=f.WPARadiusIP.value.trim();params.WPARadiusPort=f.WPARadiusPort.value;params.WPARadiusKey=f.WPARadiusKey.value;params.RadiusReKeyInterval=f.RadiusReKeyInterval.value;
  }
  if(f.BSSID&&f.BSSID.value.trim()){if(!isMac(f.BSSID.value.trim()))return msg('Invalid BSSID');params.BSSID=f.BSSID.value.trim();}
  applyGoForm('/goform/wirelessBasic',params,'Applying Wireless Settings',15);
}
function saveAdv(e){
  e.preventDefault();
  const f=e.target,isSta=(S.cf.network_type==='0'),stbc=(S.ex&&S.ex.rf&&S.ex.rf.stbc)==='1'?'1':'0';
  const params={nowMode:isSta?'stationMode':'apMode',PowerSelection:f.PowerSelection.value,AdvancedCoding:f.AdvancedCoding.value,ERPProtectionType:f.ERPProtectionType.value,ProtectionType:f.ProtectionType.value,STBC:stbc,Use11QMap:f.Use11QMap.value};
  if(isSta){params.EthDownUp=f.EthDownUp.value;}
  else{params.HiddenSSID=f.HiddenSSID.checked?'1':'0';params.APforwarding=f.APforwarding.checked?'1':'0';params.OverlappingBSSProtection=f.OverlappingBSSProtection.checked?'1':'0';params.ReliableMulticast=f.ReliableMulticast.checked?'1':'0';params.RadarDetect=f.RadarDetect.checked?'1':'0';params.AocsRestrictCh=f.AocsRestrictCh.value.trim()||'None';}
  applyGoForm('/goform/advancedWireless',params,'Applying Advanced Wireless',12);
}
async function saveRf(e){
  e.preventDefault();const f=e.target;
  try{
    msg('Applying RF driver tuning...');
    await postCtl({action:'wlan_rf',max_conn:f.max_conn.value,beacon:f.beacon.value,dtim:f.dtim.value,rts:f.rts.value,sta_ka_to:f.sta_ka_to.value,short_preamble:f.short_preamble.checked?'1':'0',short_slot:f.short_slot.checked?'1':'0',stbc:f.stbc.checked?'1':'0',short_gi:f.short_gi.checked?'1':'0'});
    S.dirty=false;await refreshAll(false);msg('RF parameters applied live');
  }catch(err){msg(err.message);}
}
function delAcl(i){S.aclList.splice(i,1);S.dirty=true;updAclTable();}
function addAcl(){
  const m=$('acl_new').value.trim().toUpperCase();
  if(!isMac(m))return msg('Invalid MAC format');
  if(S.aclList.length>=32)return msg('Max 32 MAC entries');
  if(!S.aclList.includes(m)){S.aclList.push(m);S.dirty=true;}
  $('acl_new').value='';
  updAclTable();
}
async function saveAcl(e){
  e.preventDefault();
  try{msg('Updating wireless ACL...');await postCtl({action:'wlan_acl',mode:$('acl_mode').value,macs:S.aclList.join('\n')});S.dirty=false;await refreshAll(true);ren();msg('Wireless MAC filter applied');}
  catch(err){msg(err.message);}
}

async function loadWmm(){
  try{
    S.wm=await getJ('/api/wmm.json');
    const sel=$('wmmac'),cur=S.wm.current_wmm||'0';
    if(sel&&!sel.dataset.userSet){sel.value=cur;}
    fillWmmCat(sel?sel.value:cur);
  }catch{msg('Failed to load WMM');}
}
function fillWmmCat(idx){
  const names=['AC_BK','AC_BE','AC_VI','AC_VO'],d=(S.wm&&S.wm.ac&&S.wm.ac[names[idx|0]])||{};
  if($('wm_ua'))$('wm_ua').value=d.UseAggregation||'0';if($('wm_aa'))$('wm_aa').value=d.AcceptAggregation||'1';
  if($('wm_mp'))$('wm_mp').value=d.MaxNumOfPackets||'7';if($('wm_mb'))$('wm_mb').value=d.MaxNumOfBytes||'12000';
  if($('wm_ti'))$('wm_ti').value=d.TimeoutInterval||'3';if($('wm_ms'))$('wm_ms').value=d.MinSizeOfPacketInAggr||'10';
  if($('wm_ad'))$('wm_ad').value=d.ADDBATimeout||'0';if($('wm_aw'))$('wm_aw').value=d.AggregationWindowSize||'64';
  if($('wm_sai'))$('wm_sai').value=d.AIFSN||'3';if($('wm_stx'))$('wm_stx').value=d.TXOP||'0';
  if($('wm_aai'))$('wm_aai').value=d.AIFSN_AP||'3';if($('wm_atx'))$('wm_atx').value=d.TXOP_AP||'0';
  const cws=cwOpts(10);
  if($('wm_smin'))$('wm_smin').innerHTML=opt(cws,d.CWmin||'4');if($('wm_smax'))$('wm_smax').innerHTML=opt(cws,d.CWmax||'10');
  if($('wm_amin'))$('wm_amin').innerHTML=opt(cws,d.CWmin_AP||'4');if($('wm_amax'))$('wm_amax').innerHTML=opt(cws,d.CWmax_AP||'10');
}
function saveWmm(e){
  e.preventDefault();const f=e.target,isSta=(S.cf.network_type==='0');
  applyGoForm('/goform/accessControl',{nowMode:isSta?'stationMode':'apMode',CurrentWMM:f.accessMode.value,accessMode:f.accessMode.value,AC_BK_UseAggregation:f.AC_BK_UseAggregation.value,AC_BK_AcceptAggregation:f.AC_BK_AcceptAggregation.value,AC_BK_MaxNumOfPackets:f.AC_BK_MaxNumOfPackets.value,AC_BK_MaxNumOfBytes:f.AC_BK_MaxNumOfBytes.value,AC_BK_TimeoutInterval:f.AC_BK_TimeoutInterval.value,AC_BK_MinSizeOfPacketInAggr:f.AC_BK_MinSizeOfPacketInAggr.value,AC_BK_ADDBATimeout:f.AC_BK_ADDBATimeout.value,AC_BK_AggregationWindowSize:f.AC_BK_AggregationWindowSize.value,selectCWMinSTA:f.selectCWMinSTA.value,selectCWMaxSTA:f.selectCWMaxSTA.value,AC_BK_AIFSN:f.AC_BK_AIFSN.value,AC_BK_TXOP:f.AC_BK_TXOP.value,selectCWMinAP:f.selectCWMinAP.value,selectCWMaxAP:f.selectCWMaxAP.value,AC_BK_AIFSN_AP:f.AC_BK_AIFSN_AP.value,AC_BK_TXOP_AP:f.AC_BK_TXOP_AP.value},'Applying WMM QoS Settings',12);
}
async function startWps(mode){
  if(modalTimer){clearInterval(modalTimer);modalTimer=null;}
  const isSta=(S.cf.network_type==='0');
  const params={networkType:isSta?'STA':'AP',nowMode:mode};
  if(!isSta&&mode==='getPin'){
    const pin=prompt('Enter 8-digit WPS PIN from client device:');
    if(pin===null)return;
    const cleanPin=pin.replace(/[\s-]/g,'');
    if(!/^\d{8}$/.test(cleanPin))return msg('WPS PIN must be exactly 8 digits');
    params.clientPin=cleanPin;
  }
  try{
    showModal('Wi-Fi Protected Setup','Starting WPS ('+mode+')...',5,'Press WPS button on peer device...',true);
    wpsAbort=async()=>{hideModal();postForm('/goform/cleanWPSFailTemp',{}).catch(()=>{});msg('WPS cancelled');};
    await postForm('/goform/startWPS',params);
    let ticks=0,inFlight=false;
    modalTimer=setInterval(async()=>{
      if(inFlight)return;
      inFlight=true;ticks++;
      try{
        const txt=await getT('/goform/getCurrentWPSStatus'),st=(txt.split(',')[0]||'').trim();
        if(st==='99'){hideModal();postForm('/goform/cleanWPSTemp',{}).catch(()=>{});msg('WPS Connected!');refreshAll().then(ren);return;}
        if(['10','11','12','13'].includes(st)){hideModal();postForm('/goform/cleanWPSFailTemp',{}).catch(()=>{});msg('WPS failed (code '+st+')');return;}
        const label=st==='1'?'Searching for peer...':st==='2'?'Registering credentials...':st==='3'?'Connecting...':'Waiting for peer WPS...';
        showModal('Wi-Fi Protected Setup',label,Math.min(95,ticks*2),'Press Cancel to abort',true);
      }catch{}finally{inFlight=false;}
      if(ticks>=60){hideModal();postForm('/goform/cleanWPSFailTemp',{}).catch(()=>{});msg('WPS timed out');}
    },2000);
  }catch(err){hideModal();msg('WPS error: '+err.message);}
}

function pSurvey(){
  const isSta=(S.cf.network_type==='0'),aps=S.aps,sel=S.conAp;
  const rows=aps.length?aps.map((a,i)=>`<tr>${isSta?`<td><input class="w0" type="radio" name="ap" value="${i}"${S.selAp===i?' checked':''} onchange="S.selAp=${i}"></td>`:''}<td>${esc(a.ssid||'<hidden>')}</td><td class="m">${esc(a.bssid)}</td><td class="m">${esc(a.ch)}</td><td>${esc(a.sig)}</td><td>${esc(a.enc)}</td></tr>`).join(''):`<tr><td colspan="${isSta?6:5}" class="sub">No scan results loaded. Click Refresh Scan to survey nearby APs.</td></tr>`;
  const conBox=(isSta&&sel)?`<div class="p"><h2>Connect to Peer: ${esc(sel.ssid||sel.bssid)}</h2><form onsubmit="connectAp(event)"><div class="f"><label>SSID</label><input name="essid" value="${esc(sel.ssid)}" ${sel.ssid?'readonly':''} required><label>Security</label><input value="${esc(sel.enc)}" readonly>${sel.enc==='WEP'?`<label>WEP Length / Key 1</label><div class="r"><select name="wepLen"><option value="64">64-bit</option><option value="128">128-bit</option></select><input name="wepKey" required></div>`:''}${sel.enc.indexOf('WPA')===0?`<label>WPA Passphrase</label><input type="password" name="psk" required minlength="8" maxlength="64">`:''}</div><div class="z"><button type="button" class="t" onclick="S.conAp=null;ren()">Cancel</button><button class="t p">Connect</button></div></form></div>`:'';
  return `<div class="p"><h2>Wireless Network Site Survey<small class="sub">${aps.length} networks</small></h2><table><thead><tr>${isSta?'<th></th>':''}<th>SSID</th><th>BSSID</th><th>Ch</th><th>Signal</th><th>Security</th></tr></thead><tbody>${rows}</tbody></table><div class="z"><button class="t" onclick="runSurvey()">Refresh Scan</button>${isSta?'<button class="t p" onclick="prepConnect()">Connect</button>':''}</div></div>${conBox}`;
}
async function runSurvey(){
  try{
    msg('Scanning wireless...');
    const html=await postForm('/goform/updateSiteSurvey',{req:'scan'});
    const doc=new DOMParser().parseFromString(html,'text/html'),cntEl=doc.getElementById('arrayCount'),cnt=cntEl?(parseInt(cntEl.value,10)||0):64,list=[];
    for(let i=0;i<cnt;i++){
      const eEl=doc.getElementById('ESSID_'+i),bEl=doc.getElementById('BSSID_'+i),cEl=doc.getElementById('channel_'+i),tEl=doc.getElementById('encryType_'+i),sEl=doc.getElementById('singalLevel_'+i)||doc.getElementById('signalLevel_'+i);
      if(!eEl&&!bEl)continue;
      const sig=sEl?sEl.textContent.trim():'';
      list.push({ssid:(eEl?eEl.textContent.replace(/[\r\n]/g,''):''),bssid:bEl?bEl.value.trim():'',ch:cEl?cEl.value.trim():'',sig:sig||'-',enc:tEl?tEl.value.trim():'Disabled'});
    }
    S.aps=list;S.selAp=list.length?0:-1;ren();msg(`Found ${list.length} networks`);
  }catch(err){msg('Survey failed: '+err.message);}
}
function prepConnect(){
  if(S.selAp<0||!S.aps[S.selAp])return msg('Select a network first');
  const a=S.aps[S.selAp];if(a.enc.indexOf('Enterprise')!==-1)return msg('Enterprise 802.1X not supported here');S.conAp=a;ren();
}
function connectAp(e){
  e.preventDefault();const f=e.target,a=S.conAp;if(!a)return;
  const params={nowMode:'stationMode',activeMode:'connectToAP',BSSID:a.bssid,ESSID:f.essid.value,rebootNeed:a.ssid?'0':'1'};
  if(a.enc==='Disabled'||a.enc==='Open'){params.securityMode='1';params.WPAPersonalMode='';}
  else if(a.enc==='WEP'){
    const kl=f.wepLen.value,k0=f.wepKey.value.trim().replace(/^0[xX]/,'');
    const ok=(kl==='128')?(/^[0-9A-Fa-f]{26}$/.test(k0)||k0.length===13):(/^[0-9A-Fa-f]{10}$/.test(k0)||k0.length===5);
    if(!ok)return msg('Invalid WEP key');
    params.securityMode='2';params.WPAPersonalMode='';params.defaultWEPKey='0';params.WEPAuth='3';params.WEPKeyLength=kl;params.WEPKey0=k0;
  }
  else{params.securityMode='3';params.WPAPersonalMode=(a.enc==='WPA-Personal')?'1':(a.enc==='WPA2-Personal Mixed'?'3':'2');params.WPAPersonalEncryption=(a.enc==='WPA-Personal')?'0':(a.enc==='WPA2-Personal'?'1':'2');params.WPAPSK=f.psk.value;}
  S.conAp=null;applyGoForm('/goform/stationScan',params,'Connecting to '+params.ESSID,25);
}
