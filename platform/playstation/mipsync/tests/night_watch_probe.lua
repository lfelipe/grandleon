-- SPDX-License-Identifier: MIT
-- Drive a production disc with raw pad packets and check the scene it submits.
local ffi, bit = require('ffi'), require('bit')
local stages = dofile('/probe/bindings.lua')
local players = assert(tonumber(os.getenv('SIGHT_PLAYERS')))
local phase = assert(os.getenv('SIGHT_PHASE'))
local U = {browse=0, move=1, action=2, attack=3, result=7, moment=13,
           title=14, players=15, story=16, objective=17, aftermath=18, error=19,
           overview=23, stats=27, rewards=29, retry=31, notice=33}
local B = {cross=0x4000, up=0x0010, right=0x0020, down=0x0040, left=0x0080}
local held, hooks, returns = {0, 0}, {}, {}
local frame, earliest = 0, 15
local ui, pending, shot, exit
local step, shots = 'opening', {}

local function ptr(address, kind)
  assert(address >= 0x80000000 and address < 0x80200000, 'address outside base RAM')
  return ffi.cast(kind, PCSX.getMemPtr() + bit.band(address, 0x1fffff))
end
local function loaded(stage)
  return ffi.string(ptr(stage.ui, 'const char*'), #stage.code) == stage.code
end
local function entity(stage, table_address, slot)
  local index = ptr(table_address, 'const uint32_t*')[slot]
  return stage.entities + index * stage.layout.ps1_entity.size
end
local function check_view(stage)
  local layout = stage.layout
  local vector = ptr(stage.snapshot + layout.EncounterSnapshot.player_sight, 'const uint32_t*')
  assert(vector[1] - vector[0] == stage.cells, 'invalid projected sight dimensions')
  local state = ptr(tonumber(vector[0]), 'const uint8_t*')
  local visible, remembered, enemies = 0, 0, 0
  for slot = 0, stage.cells - 1 do
    local value = state[slot]
    assert(value <= 2, 'invalid sight value')
    if value == 2 then visible = visible + 1 end
    if value == 1 then remembered = remembered + 1 end
    local cell = entity(stage, stage.surface, slot)
    local mesh = ptr(cell + layout.ps1_entity.mesh_index, 'const uint16_t*')[0]
    local expected = value == 0 and stage.unknown or (value == 1 and stage.remembered or 2) + slot
    assert(mesh == expected, 'rendered cell has the wrong mesh at ' .. slot)
    assert(ptr(cell + layout.ps1_entity.mesh_enabled, 'const uint8_t*')[0] ~= 0, 'missing floor cell')
  end
  local units = ptr(stage.snapshot + layout.EncounterSnapshot.units, 'const uint32_t*')
  for address = tonumber(units[0]), tonumber(units[1]) - layout.UnitSnapshot.size, layout.UnitSnapshot.size do
    if ptr(address + layout.UnitSnapshot.side, 'const uint8_t*')[0] == 1 then enemies = enemies + 1 end
  end
  local drawn = 0
  for _, slot in ipairs(stage.enemies) do
    local actor = entity(stage, stage.units, slot)
    if ptr(actor + layout.ps1_entity.mesh_enabled, 'const uint8_t*')[0] ~= 0 then drawn = drawn + 1 end
  end
  assert(drawn == enemies, 'board draws the wrong number of enemies')
  return visible, remembered, enemies
end
local function capture(stage, name, stop, check_meshes)
  local peak = ptr(stage.heap_peak, 'const uint32_t*')[0]
  local capacity = ptr(stage.heap_total, 'const uint32_t*')[0]
  assert(peak > 0 and peak <= capacity, 'invalid gameplay heap counters')
  if check_meshes then
    local visible, remembered, enemies = check_view(stage)
    print(string.format('PS1_SIGHT_VIEW %s stage=%d visible=%d remembered=%d enemies=%d peak=%d capacity=%d',
                        name, stage.index, visible, remembered, enemies, peak, capacity))
  end
  shots[name] = true
  shot = {name=name, at=frame+4, stop=stop}
end
local function point(stage, seat, x, y)
  local cell = ptr(stage.cursors + 4 * (seat - 1), 'const int16_t*')
  if cell[0] ~= x then return cell[0] < x and B.right or B.left end
  if cell[1] ~= y then return cell[1] < y and B.up or B.down end
  return B.cross
end
local function wait_action()
  return ui.menu == ui.count - 1 and B.cross or B.down
end
local function select_and_move(stage, seat, from_x, from_y, to_x, to_y)
  if ui.mode == U.browse then return point(stage, seat, from_x, from_y), seat end
  if ui.mode == U.move then return point(stage, seat, to_x, to_y), seat end
  return 0, seat
end

local function decide(stage)
  if not ui or ui.stage ~= stage then return 0, 1 end
  if phase == 'enemy_full' and ui.mode == U.notice then
    assert(ui.headline == 'SAVE DATA IS NOT AVAILABLE', 'wrong checkpoint error')
    capture(stage, 'blocked', true, true)
    return 0, 1
  end
  if ui.mode == U.error or ui.mode == U.notice then error('battle or card error ' .. ui.headline) end
  if ui.mode == U.title then
    local fresh = phase == 'play' or phase == 'courtyard' or phase == 'retry_opening' or phase == 'retreat_checkpoint'
    local row = fresh and 0 or 1
    return ui.campaign == row and B.cross or B.down, 1
  end
  if ui.mode == U.players then return ui.campaign == players - 1 and B.cross or B.down, 1 end
  if ui.mode == U.story or ui.mode == U.objective or ui.mode == U.overview or
     ui.mode == U.moment or ui.mode == U.rewards then return B.cross, 1 end
  if ui.mode == U.result and step == 'retreated' then
    assert(not ui.close_view, 'an anonymous strike opened a combat close-up')
  end
  if ui.mode == U.result or ptr(stage.motion + stage.layout.BoardMotion.active, 'const uint8_t*')[0] ~= 0 then
    return 0, 1
  end
  if (phase == 'resume' or phase == 'resume_gate' or phase == 'retry_opening' or
      phase == 'enemy_resume') and ui.mode == U.browse then
    if phase == 'resume_gate' then assert(stage.index == 2, 'resume did not reach Gate') end
    capture(stage, 'resumed', true, true)
    return 0, 1
  end
  if phase == 'defeat' and ui.mode == U.retry then
    capture(stage, 'defeat', true, false)
    return 0, 1
  end
  if phase == 'rewind' then
    if ui.mode == U.retry then return B.cross, 1 end
    if ui.mode == U.browse then capture(stage, 'rewound', true, true) end
    return 0, 1
  end
  if phase == 'enemy_full' then
    if ui.mode == U.browse then return point(stage, 1, 2, 2), 1 end
    if ui.mode == U.action then return wait_action(), 1 end
    return 0, 1
  end
  if phase == 'courtyard' or phase == 'gate' or phase == 'gate_checkpoint' then
    local target_stage = phase == 'courtyard' and 1 or 2
    if ui.mode == U.aftermath or ui.mode == U.stats then
      if stage.index < target_stage then return B.cross, 1 end
      capture(stage, 'settled', true, false)
      return 0, 1
    end
    assert(stage.index == target_stage, 'unexpected stage while settling')
    local x, y = target_stage == 1 and 2 or 1, target_stage == 1 and 2 or 4
    local to_x, to_y = 3, target_stage == 1 and 1 or 4
    if ui.mode == U.browse and not shots.opening then
      capture(stage, 'opening', false, true)
      return 0, 1
    end
    if ui.mode == U.action then
      if phase == 'gate_checkpoint' then capture(stage, 'gate_checkpoint', true, true); return 0, 1 end
      if not shots.revealed then capture(stage, 'revealed', false, true); return 0, 1 end
      return ui.menu == 0 and B.cross or B.up, 1
    end
    if ui.mode == U.attack then
      local button = point(stage, 1, 4, target_stage == 1 and 2 or 4)
      if button == B.cross then step = 'struck' end
      return button, 1
    end
    if step == 'struck' then
      return select_and_move(stage, 1, to_x, to_y, to_x, to_y)
    end
    return select_and_move(stage, 1, x, y, to_x, to_y)
  end
  if step == 'opening' and ui.mode == U.browse then
    capture(stage, 'opening', false, true)
    step = 'out'
    return 0, 1
  end
  if players == 2 then
    if step == 'out' then
      if ui.mode == U.action then
        local button = wait_action()
        if button == B.cross then step = 'patrol' end
        return button, 1
      end
      return select_and_move(stage, 1, 2, 2, 2, 2)
    end
    if ui.mode == U.action then capture(stage, 'second_seat', true, true); return 0, 2 end
    return select_and_move(stage, 2, 7, 3, 5, 3)
  end
  if step == 'out' then
    if ui.mode == U.action then
      if not shots.revealed then capture(stage, 'revealed', false, true); return 0, 1 end
      local button = wait_action()
      if button == B.cross then step = 'back' end
      return button, 1
    end
    return select_and_move(stage, 1, 2, 2, 3, 1)
  end
  if step == 'back' then
    if ui.mode == U.action then
      if phase == 'retreat_checkpoint' then capture(stage, 'checkpoint', true, true); return 0, 1 end
      if not shots.remembered then capture(stage, 'remembered', false, true); return 0, 1 end
      local button = wait_action()
      if button == B.cross then step = 'retreated' end
      return button, 1
    end
    return select_and_move(stage, 1, 3, 1, 2, 2)
  end
  if step == 'retreated' and ui.mode == U.browse then capture(stage, 'retreated', true, true) end
  return 0, 1
end

for _, stage in ipairs(stages) do
  hooks[#hooks + 1] = PCSX.addBreakpoint(stage.ui, 'Exec', 4, 'Track battle UI', function()
    if not loaded(stage) then return true end
    local registers = PCSX.getRegisters().GPR.n
    local address = tonumber(registers.ra)
    pending = {address=address, output=tonumber(registers.a0), stage=stage}
    if not returns[address] then
      returns[address] = PCSX.addBreakpoint(address, 'Exec', 4, 'Read battle UI', function()
        if pending and pending.address == address then
          local value = ptr(pending.output, 'const grandleon_ui_state*')[0]
          ui = {stage=pending.stage, mode=tonumber(value.mode), menu=tonumber(value.menu_index),
                count=tonumber(value.menu_count), campaign=tonumber(value.campaign_menu_index),
                close_view=value.combat_view_active ~= 0,
                headline=value.headline ~= 0 and ffi.string(ptr(tonumber(value.headline), 'const char*')) or ''}
          pending = nil
        end
        return true
      end)
    end
    return true
  end)
  for player = 1, 2 do
    local address = stage.pads + (player - 1) * 34
    hooks[#hooks + 1] = PCSX.addBreakpoint(address, 'Read', 1, 'Supply digital pads', function()
      if loaded(stage) then
        local raw = ptr(address, 'uint8_t*')
        local buttons = bit.band(bit.bnot(held[player]), 0xffff)
        raw[0] = player <= players and 0 or 0xff
        raw[1] = 0x41
        raw[2] = bit.band(buttons, 255)
        raw[3] = bit.rshift(buttons, 8)
      end
      return true
    end)
  end
  hooks[#hooks + 1] = PCSX.addBreakpoint(stage.update, 'Exec', 4, 'Run sight route', function()
    if not loaded(stage) then return true end
    frame = frame + 1
    held[1], held[2] = 0, 0
    if not shot and exit == nil and frame >= earliest then
      local ok, button, player = pcall(decide, stage)
      if not ok then print('PS1_SIGHT_FAIL ' .. tostring(button)); exit = 1
      elseif button ~= 0 then
        held[player] = button
        earliest = frame + 12
        print(string.format('PS1_SIGHT_PAD stage=%d seat=%d button=%x mode=%d step=%s',
                            stage.index, player, button, ui.mode, step))
      end
    end
    if frame > 6000 then print('PS1_SIGHT_FAIL traversal timed out at ' .. step); exit = 1 end
    return true
  end)
end
sight_hooks, sight_returns = hooks, returns
sight_listener = PCSX.Events.createEventListener('GPU::Vsync', function()
  if shot and frame >= shot.at then
    local image = PCSX.GPU.takeScreenShot()
    local file = Support.File.open('/out/' .. shot.name .. '.bin', 'TRUNCATE')
    file:writeMoveSlice(image.data)
    file:close()
    if shot.stop then
      print(string.format('PS1_SIGHT_PASS phase=%s players=%d', phase, players))
      exit = 0
    end
    shot = nil
  end
  if exit ~= nil then PCSX.quit(exit) end
end)
