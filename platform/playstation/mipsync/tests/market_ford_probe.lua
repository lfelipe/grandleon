-- SPDX-License-Identifier: MIT
-- Inject raw pad packets and observe the production UI across both stage executables.
local ffi,bit = require('ffi'),require('bit')
local bindings = dofile('/probe/bindings.lua')
local players = assert(tonumber(os.getenv('FORD_PLAYERS')))
local phase = assert(os.getenv('FORD_PHASE'))
local U = {browse=0,move=1,action=2,attack=3,deployment=6,result=7,opponent=8,complete=9,pause=10,moment=13,
           title=14,players=15,story=16,objective=17,aftermath=18,error=19,overview=23,
           stats=27,rewards=29,retry=31,merchant=32,notice=33}
local B = {cross=0x4000,circle=0x2000,start=0x0008,up=0x0010,right=0x0020,down=0x0040,left=0x0080}
local hooks, returns = {}, {}
local frame, earliest = 0, 15
local observed, pending, ending, shot
local offer_captured, wrong_seat_checked
local held = {0,0}
local round_step = 'wait'
local waited_round
local bought_for_retry, retry_pressed
local taps=0

local function ptr(address, kind)
  assert(address >= 0x80000000 and address < 0x80200000, 'outside main RAM')
  return ffi.cast(kind, PCSX.getMemPtr()+bit.band(address,0x1fffff))
end
local function matches(stage)
  return ffi.string(ptr(stage.ui,'const char*'),#stage.code)==stage.code
end
local function string_at(address)
  if address == 0 then return '' end
  return ffi.string(ptr(address,'const char*'),math.min(128,0x80200000-address)):match('^[^%z]*')
end
local function capture(name,quit)
  local stage=observed.stage
  local capacity=ptr(stage.heap_total,'const uint32_t*')[0]
  local peak=ptr(stage.heap_peak,'const uint32_t*')[0]
  assert(peak>0 and peak<=capacity,'invalid allocator counters')
  print(string.format('PS1_FORD_HEAP checkpoint=%s peak=%d capacity=%d',name,peak,capacity))
  shot={name=name,at=frame+4,quit=quit}
end
local function point_to(stage,x,y)
  local position=ptr(stage.cursor,'const int16_t*')
  if position[0]~=x then return position[0]<x and B.right or B.left end
  if position[1]~=y then return position[1]<y and B.down or B.up end
  return B.cross
end
local handoff = phase=='handoff' and dofile('/scripts/controller_handoff_cases.lua')(U,B,ptr) or nil
local function ready_ally(stage)
  local snapshot, unit=stage.layout.EncounterSnapshot,stage.layout.UnitSnapshot
  local array=ptr(stage.snapshot+snapshot.units,'const uint32_t*')
  for address=tonumber(array[0]),tonumber(array[1])-unit.size,unit.size do
    if ptr(address+unit.side,'const uint8_t*')[0]==0 and
       ptr(address+unit.health,'const int16_t*')[0]>0 and
       ptr(address+unit.has_acted,'const uint8_t*')[0]==0 then
      local position=ptr(address+unit.position,'const int16_t*')
      return position[0],position[1]
    end
  end
end
local function decide(stage)
  if not observed or observed.stage~=stage then return 0,1 end
  local ui=observed
  if ui.mode==U.error and phase=='linked-file' then
    assert(ui.body=='SAVE DATA IS NOT AVAILABLE','unexpected linked card message '..ui.body)
    capture('linked-file-refused',true)
    return 0,1
  end
  if ui.mode==U.error then error('campaign save error '..ui.headline) end
  if ui.mode==U.title then
    local row=(phase=='buy' or phase=='prepared' or phase=='formation' or phase=='handoff' or phase=='linked-file') and 0 or 1
    return ui.campaign==row and B.cross or B.down,1
  end
  if ui.mode==U.players then return ui.campaign==players-1 and B.cross or B.down,1 end
  if ui.mode==U.story or ui.mode==U.objective or ui.mode==U.overview or ui.mode==U.moment or ui.mode==U.rewards then return B.cross,1 end
  if not stage.merchant then
    if ui.mode==U.aftermath then return B.cross,1 end
    if ui.mode==U.browse then
      local cell=ptr(stage.cursors,'const int16_t*')[0]
      return cell==1 and B.cross or cell>1 and B.left or B.right,1
    end
    if ui.mode==U.move then return B.cross,1 end
    if ui.mode==U.action then return ui.menu==1 and B.cross or B.down,1 end
    if ui.mode==U.attack then return B.cross,1 end
    return 0,1
  end
  if phase=='formation' then
    if ui.mode==U.deployment then
      local x=ready_ally(stage)
      if x==1 then return B.start,1 end
      return point_to(stage,ui.deploy_selected and 1 or 0,1),1
    end
    if ui.mode==U.browse then
      assert(ready_ally(stage)==1,'Aren must begin at the changed formation tile')
      capture('formation',true)
    end
    return 0,1
  end
  if phase=='defeated' then
    if ui.mode==U.retry then
      capture('defeated',true)
    elseif ui.mode==U.notice then
      assert(ui.headline=='PURCHASED','merchant should accept deployment-side purchase')
      bought_for_retry=true
      return B.cross,1
    elseif ui.mode==U.merchant then
      assert(ui.body=='Field Tonic' and ui.can_buy,'bad retry offer '..ui.body)
      return B.cross,1
    elseif ui.mode==U.browse then
      if not bought_for_retry then return point_to(stage,1,1),1 end
      local x,y=ready_ally(stage)
      if x then return point_to(stage,x,y),1 end
    elseif ui.mode==U.move then
      return B.cross,1
    elseif ui.mode==U.action then
      local row=bought_for_retry and ui.count-1 or 1
      return ui.menu==row and B.cross or B.down,1
    end
    return 0,1
  end
  if phase=='retry' then
    if ui.mode==U.retry then
      retry_pressed=true
      return B.cross,1
    end
    if retry_pressed and ui.mode==U.browse then
      assert(ready_ally(stage)==1,'retry must restore the changed formation tile')
      capture('retried',true)
    end
    return 0,1
  end
  if phase=='reload' then
    if ui.mode==U.browse then capture('reloaded',true) end
    return 0,1
  end
  if phase=='settle' or phase=='enemy-full' then
    if phase=='enemy-full' and ui.mode==U.notice then
      assert(ui.headline=='SAVE DATA IS NOT AVAILABLE','enemy must refuse a full card')
      capture('full-enemy',true)
      return 0,1
    end
    if ui.mode==U.aftermath or ui.mode==U.stats then capture('settled',true);return 0,1 end
    if ui.mode==U.result or ui.mode==U.opponent then return 0,1 end
    local round = tonumber(ptr(stage.snapshot+stage.layout.EncounterSnapshot.round,'const uint32_t*')[0])
    if round_step=='waited' then
      if round<=waited_round then return 0,1 end
      round_step='attack'
    end
    if round_step=='wait' then
      if ui.mode==U.browse or ui.mode==U.move then return B.cross,1 end
      if ui.mode==U.action and ui.menu == ui.count-1 then
        round_step='waited';waited_round=round;return B.cross,1
      end
      if ui.mode==U.action then return B.down,1 end
    end
    if round_step=='attack' then
      if ui.mode==U.browse then return B.cross,2 end
      if ui.mode==U.move then
        return ptr(stage.cursor,'const int16_t*')[0] == 4 and B.cross or B.right,2
      end
      if ui.mode==U.action then return ui.menu==1 and B.cross or B.down,2 end
      if ui.mode==U.attack then round_step='won';return B.cross,2 end
    end
    return 0,1
  end
  if ui.mode==U.browse then
    local at=ptr(stage.cursors,'const int16_t*')[(players-1)*2]
    local target=players==1 and 0 or 4
    if phase=='full' or phase=='resume_purchase' then target=players==1 and 1 or 3 end
    return at==target and B.cross or at>target and B.left or B.right,players
  end
  if ui.mode==U.move then
    local at=tonumber(ptr(stage.cursor,'const int16_t*')[0])
    local target=players==1 and 1 or 3
    return at==target and B.cross or at>target and B.left or B.right,players
  end
  if ui.mode==U.action then
    return ui.menu==1 and B.cross or B.down,players
  end
  if ui.mode==U.merchant then
    assert(ui.body=='Field Tonic' and ui.can_buy,'bad merchant menu '..ui.body)
    if not offer_captured then
      offer_captured=true
      capture('offer',phase=='prepared')
      return 0,players
    end
    if players==2 and not wrong_seat_checked then
      wrong_seat_checked=true
      return B.cross,1
    end
    if phase~='prepared' then return B.cross,players end
  end
  if ui.mode==U.notice then
    local expected=phase=='full' and 'SAVE DATA IS NOT AVAILABLE' or 'PURCHASED'
    assert(ui.headline==expected,'unexpected purchase result '..ui.headline)
    capture('notice',true)
    return 0,players
  end
  return 0,players
end
for _,stage in ipairs(bindings) do
  hooks[#hooks+1]=PCSX.addBreakpoint(stage.ui,'Exec',4,'Observe UI',function()
    if not matches(stage) then return true end
    local regs=PCSX.getRegisters().GPR.n
    local address=tonumber(regs.ra)
    pending={address=address,output=tonumber(regs.a0),stage=stage}
    if not returns[address] then
      returns[address]=PCSX.addBreakpoint(address,'Exec',4,'Inspect completed UI',function()
        if pending and pending.address==address then
          local value=ptr(pending.output,'const grandleon_ui_state*')[0]
          observed={stage=pending.stage,mode=tonumber(value.mode),menu=tonumber(value.menu_index),
                    count=tonumber(value.menu_count),campaign=tonumber(value.campaign_menu_index),
                    pause=tonumber(value.pause_menu_index),
                    headline=string_at(tonumber(value.headline)),body=string_at(tonumber(value.body)),
                    can_buy=value.merchant_can_buy~=0,deploy_selected=value.deployment_selected~=0}
          pending=nil
        end
        return true
      end)
    end
    return true
  end)
  for player=1,2 do
    local address=stage.pads+(player-1)*34
    hooks[#hooks+1]=PCSX.addBreakpoint(address,'Read',1,'Supply pad packets',function()
      if matches(stage) then
        local raw=ptr(address,'uint8_t*')
        local buttons=bit.band(bit.bnot(held[player]),0xffff)
        local sample=handoff and handoff.sample(player)
        raw[0]=player<=players and not (sample and sample.unplugged) and 0 or 0xff
        raw[1]=sample and sample.stick and 0x73 or 0x41
        raw[2]=bit.band(buttons,255);raw[3]=bit.rshift(buttons,8)
        raw[4],raw[5],raw[6],raw[7]=128,128,sample and sample.stick or 128,128
      end
      return true
    end)
  end
  hooks[#hooks+1]=PCSX.addBreakpoint(stage.update,'Exec',4,'Drive measured player path',function()
    if not matches(stage) then return true end
    frame=frame+1;held[1]=0;held[2]=0
    if frame>5600 and ending==nil then print('PS1_FORD_FAIL traversal timed out');ending=1 end
    if handoff and ending==nil then
      local regs=PCSX.getRegisters().GPR.n
      local ok,active,done=pcall(handoff.advance,frame,observed,stage,
          bit.band(tonumber(regs.a0),0xffff),bit.band(tonumber(regs.a1),0xffff),held)
      if not ok then print('PS1_FORD_FAIL '..tostring(active));ending=1;return true end
      if done then capture('handoff',true);return true end
      if active then return true end
    end
    if not shot and ending==nil and frame>=earliest then
      local ok,button,player=pcall(decide,stage)
      if not ok then print('PS1_FORD_FAIL '..tostring(button));ending=1
      elseif button~=0 then
        held[player]=button;earliest=frame+12;taps=taps+1
        print(string.format('PS1_FORD_PAD stage=%d player=%d button=%x mode=%d cursor=%d',stage.merchant and 2 or 1,player,button,observed.mode,ptr(stage.cursor,'const int16_t*')[0]))
      end
    end
    return true
  end)
end
ford_hooks,ford_returns=hooks,returns
ford_listener=PCSX.Events.createEventListener('GPU::Vsync',function()
  if shot and frame>=shot.at then
    local pending_shot=shot
    shot=nil
    local image=PCSX.GPU.takeScreenShot()
    local file=Support.File.open('/out/'..pending_shot.name..'.bin','TRUNCATE')
    file:writeMoveSlice(image.data);file:close()
    if pending_shot.quit then
      print(string.format('PS1_FORD_PASS phase=%s players=%d taps=%d',phase,players,taps))
      ending=0
    end
  end
  if ending~=nil then PCSX.quit(ending) end
end)
