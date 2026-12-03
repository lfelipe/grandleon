-- SPDX-License-Identifier: MIT
-- Drive the exported campaign using digital pad packets at both seats.
local ffi, bit = require('ffi'), require('bit')
local stages = dofile('/probe/bindings.lua')
local phase = assert(os.getenv('WORN_PHASE'))
local U = {browse=0, move=1, action=2, attack=3, result=7, pause=10, title=14, players=15,
           story=16, objective=17, aftermath=18, error=19, overview=23, pack=24, stats=27,
           rewards=29, notice=33}
local B = {cross=0x4000, circle=0x2000, start=0x0008, up=0x0010, right=0x0020, down=0x0040, left=0x0080}
local held, hooks, returns = {0, 0}, {}, {}
local frame, earliest = 0, 15
local ui, pending, shot, exit
local step = 'open'

local function ptr(address, kind)
  assert(address >= 0x80000000 and address < 0x80200000, 'address outside main RAM')
  return ffi.cast(kind, PCSX.getMemPtr() + bit.band(address, 0x1fffff))
end

local function loaded(stage)
  return ffi.string(ptr(stage.ui, 'const char*'), #stage.code) == stage.code
end

local function capture(stage, name, stop)
  local peak = ptr(stage.heap_peak, 'const uint32_t*')[0]
  local capacity = ptr(stage.heap_total, 'const uint32_t*')[0]
  assert(peak > 0 and peak <= capacity, 'invalid gameplay allocator counters')
  print(string.format('PS1_WORN_HEAP %s stage=%d peak=%d capacity=%d', name, stage.index, peak, capacity))
  shot = {name=name, at=frame+4, stop=stop}
end

local function point(stage, player, x, y)
  local address = ui.mode == U.move and stage.cursor or stage.cursors + 4 * (player - 1)
  local cell = ptr(address, 'const int16_t*')
  if cell[0] ~= x then return cell[0] < x and B.right or B.left end
  -- Hardware up follows the camera, which faces the board from positive Z.
  if cell[1] ~= y then return cell[1] < y and B.up or B.down end
  return B.cross
end

local function choose(row, next_step)
  assert(row >= 0 and row < ui.count, 'expected choice is missing')
  if ui.row ~= row then return (row - ui.row) % ui.count <= ui.count / 2 and B.down or B.up end
  step = next_step
  return B.cross
end

local function decide(stage)
  if not ui or ui.stage ~= stage then return 0,1 end
  local mode = ui.mode
  if mode == U.title and phase == 'invalid-card' then
    assert(not ui.can_continue, 'out-of-range condition was admitted')
    capture(stage, 'invalid-card', true)
    return 0,1
  end
  if mode == U.title then
    local row = phase == 'transfer' and 0 or 1
    return ui.campaign == row and B.cross or B.down,1
  end
  if mode == U.players then return ui.campaign == 1 and B.cross or B.down,1 end
  if mode == U.aftermath and phase == 'settle' then
    capture(stage, 'settled', true)
    return 0,1
  end
  if mode == U.story or mode == U.objective or mode == U.overview or mode == U.aftermath or
     mode == U.stats or mode == U.rewards then return B.cross,1 end
  if mode == U.notice and phase == 'near-full' then
    assert(ui.headline == 'SAVE DATA IS NOT AVAILABLE', 'unexpected card notice '..ui.headline)
    capture(stage, 'near-full', true)
    return 0,1
  end
  assert(mode ~= U.error and mode ~= U.notice, 'unexpected save failure '..ui.headline)
  if phase == 'gate-cold' then
    if mode == U.browse then assert(stage.index == 2); capture(stage, 'gate-cold', true) end
    return 0,1
  end
  if phase == 'settle' and stage.index == 2 then
    if mode == U.browse and step == 'open' then step='finish';return B.start,1 end
    if mode == U.pause and step == 'finish' then step='wait';return B.cross,1 end
    return 0,1
  end
  if (phase == 'near-full' or phase == 'gate') and stage.index == 1 then
    if mode == U.browse and step == 'open' then step='advance';return B.start,1 end
    if mode == U.pause and step == 'advance' then step='wait';return B.cross,1 end
    return 0,1
  end
  if phase == 'gate' and stage.index == 2 and step == 'wait' then step='open' end

  if step == 'open' then
    if mode == U.browse or mode == U.move then return point(stage,1,stage.index == 1 and 1 or 0,1),1 end
    if mode == U.action then return choose(0,stage.index == 1 and 'ordinary-page' or 'gate-drop'),1 end
  elseif step == 'ordinary-page' and mode == U.pack then
    return choose(ui.count-2,'ordinary-drop'),1
  elseif step == 'ordinary-drop' and mode == U.pack then
    return choose(2,'weapon-menu'),1
  elseif step == 'weapon-menu' and mode == U.action then
    return choose(ui.count-2,'weapon-page'),1
  elseif step == 'weapon-page' and mode == U.pack then
    return choose(ui.count-2,'weapon-aim'),1
  elseif step == 'weapon-aim' and mode == U.pack then
    return choose(0,'wrong-seat'),1
  elseif step == 'wrong-seat' and mode == U.attack and ui.valid then
    assert(ui.wear == 1 and ui.uses == 3,'seventh copy should forecast three uses')
    step='cancel-aim'
    capture(stage,'seventh-knife',false)
  elseif step == 'cancel-aim' and mode == U.attack then
    step='leave-aim';return B.cross,2
  elseif step == 'leave-aim' then
    assert(mode == U.attack,'wrong seat fired the selected copy')
    step='reselect';return B.circle,1
  elseif step == 'reselect' and mode == U.pack then
    return choose(0,'first-strike'),1
  elseif step == 'first-strike' and mode == U.attack and ui.valid then
    assert(ui.uses == 3,'forecast or cancel wore the copy')
    step='collect-pack';return B.cross,1
  elseif step == 'collect-pack' then
    if mode == U.browse or mode == U.move then return point(stage,1,1,1),1 end
    if mode == U.action then return choose(0,'collect-page'),1 end
  elseif step == 'collect-page' and mode == U.pack then
    return choose(ui.count-2,'collect-drop'),1
  elseif step == 'collect-drop' and mode == U.pack then
    return choose(0,'scout-move'),1
  elseif step == 'scout-move' then
    if mode == U.action then return B.circle,1 end
    if mode == U.move then
      local button = point(stage,1,1,0)
      if button == B.cross then step='scout-deselect' end
      return button,1
    end
  elseif step == 'scout-deselect' then
    if mode == U.action or mode == U.move then return B.circle,1 end
    local selected = ptr(stage.selected, 'const uint32_t*')
    if mode == U.browse and selected[0] == 0 and selected[1] == 0 then
      step='patrol-move';return point(stage,2,0,1),2
    end
  elseif step == 'patrol-move' then
    if mode == U.browse then return point(stage,2,0,1),2 end
    if mode == U.move then return point(stage,2,1,1),2 end
    if mode == U.action then return choose(1,'patrol-pickup'),2 end
  elseif step == 'patrol-pickup' and mode == U.pack then
    return choose(0,'transferred'),2
  elseif step == 'transferred' and mode == U.action then
    capture(stage,'transferred',true)
  elseif step == 'gate-drop' and mode == U.pack then
    return choose(0,'gate-deselect'),1
  elseif step == 'gate-deselect' then
    if mode == U.action then return B.circle,1 end
    if mode == U.move then step='gate-guest';return B.circle,1 end
  elseif step == 'gate-guest' then
    if mode == U.browse or mode == U.move then return point(stage,2,1,1),2 end
    if mode == U.action then return choose(ui.count-2,'gate-aim'),2 end
  elseif step == 'gate-aim' and mode == U.pack then
    return choose(0,'gate-strike'),2
  elseif step == 'gate-strike' and mode == U.attack and ui.valid then
    assert(ui.wear == 1 and ui.uses == 2,'Patrol should aim the worn backup in battle two')
    step='gate-used';return B.cross,2
  elseif step == 'gate-used' and mode == U.browse then
    capture(stage,'gate-used',true)
  end
  return 0,1
end

for _,stage in ipairs(stages) do
  hooks[#hooks+1]=PCSX.addBreakpoint(stage.ui,'Exec',4,'Observe Worn Blade UI',function()
    if not loaded(stage) then return true end
    local regs=PCSX.getRegisters().GPR.n
    local address=tonumber(regs.ra)
    pending={address=address,output=tonumber(regs.a0),stage=stage}
    if not returns[address] then
      returns[address]=PCSX.addBreakpoint(address,'Exec',4,'Read Worn Blade UI',function()
        if pending and pending.address==address then
          local value=ptr(pending.output,'const grandleon_ui_state*')[0]
          local headline=tonumber(value.headline)
          ui={stage=pending.stage,mode=tonumber(value.mode),row=tonumber(value.menu_index),
              count=tonumber(value.menu_count),campaign=tonumber(value.campaign_menu_index),
              can_continue=value.continue_available~=0,
              valid=value.forecast_valid~=0, uses=tonumber(value.weapon_uses), wear=tonumber(value.wear_kind),
              headline=headline~=0 and ffi.string(ptr(headline,'const char*')) or ''}
          pending=nil
        end
        return true
      end)
    end
    return true
  end)
  for player=1,2 do
    local address=stage.pads+(player-1)*34
    hooks[#hooks+1]=PCSX.addBreakpoint(address,'Read',1,'Supply digital pad',function()
      if loaded(stage) then
        local raw=ptr(address,'uint8_t*')
        local buttons=bit.band(bit.bnot(held[player]),0xffff)
        raw[0]=0;raw[1]=0x41;raw[2]=bit.band(buttons,255);raw[3]=bit.rshift(buttons,8)
      end
      return true
    end)
  end
  hooks[#hooks+1]=PCSX.addBreakpoint(stage.update,'Exec',4,'Drive Worn Blade campaign',function()
    if not loaded(stage) then return true end
    frame=frame+1;held[1]=0;held[2]=0
    if not shot and exit==nil and frame>=earliest then
      local ok,button,player=pcall(decide,stage)
      if not ok then print('PS1_WORN_FAIL '..tostring(button));exit=1
      elseif button~=0 then
        held[player]=button;earliest=frame+12
        print(string.format('PS1_WORN_PAD stage=%d player=%d button=%x mode=%d step=%s',
              stage.index,player,button,ui.mode,step))
      end
    end
    if frame>4200 then print('PS1_WORN_FAIL timed out at '..step);exit=1 end
    return true
  end)
end
worn_hooks,worn_returns=hooks,returns
worn_listener=PCSX.Events.createEventListener('GPU::Vsync',function()
  if shot and frame>=shot.at then
    local saved=shot;shot=nil
    local image=PCSX.GPU.takeScreenShot()
    local file=Support.File.open('/out/'..saved.name..'.bin','TRUNCATE')
    file:writeMoveSlice(image.data);file:close()
    if saved.stop then print('PS1_WORN_PASS phase='..phase..' players=2');exit=0 end
  end
  if exit~=nil then PCSX.quit(exit) end
end)
