-- Actual controller input and read-only observation of the compiled castle.
-- No unit, camera, visibility, simulation or timing state is edited.
local ffi = require('ffi')
local function pointer(name, kind)
  local address = assert(tonumber(os.getenv(name)), name)
  return ffi.cast(kind, PCSX.getMemPtr() + bit.band(address, 0x1fffff))
end
local campaign = pointer('GRANDLEON_CAMPAIGN_MODE_ADDRESS', 'uint8_t*')
local menu = pointer('GRANDLEON_MENU_ADDRESS', 'uint32_t*')
local moment = pointer('GRANDLEON_MOMENT_ADDRESS', 'uint8_t*')
local cursor = pointer('GRANDLEON_CURSOR_ADDRESS', 'int16_t*')
local revealed = pointer('GRANDLEON_REVEALED_ADDRESS', 'uint8_t*')
local cells = pointer('GRANDLEON_COVER_CELLS_ADDRESS', 'uint16_t*')
local count = assert(tonumber(os.getenv('GRANDLEON_COVER_COUNT')))
local camera_min_x = pointer('GRANDLEON_CAMERA_MIN_X', 'int32_t*')
local camera_max_x = pointer('GRANDLEON_CAMERA_MAX_X', 'int32_t*')
local camera_min_z = pointer('GRANDLEON_CAMERA_MIN_Z', 'int32_t*')
local camera_max_z = pointer('GRANDLEON_CAMERA_MAX_Z', 'int32_t*')
local players = tonumber(os.getenv('GRANDLEON_ROOM_PLAYERS'))
local update_address = assert(tonumber(os.getenv('GRANDLEON_UPDATE_ADDRESS')))
local update_code = pointer('GRANDLEON_UPDATE_ADDRESS', 'const uint32_t*')
local update_opcode = assert(tonumber(os.getenv('GRANDLEON_UPDATE_OPCODE')))
local update_next_opcode = assert(tonumber(os.getenv('GRANDLEON_UPDATE_NEXT_OPCODE')))
local frame, start = 0, nil
local capture, motion_due, motion_index = nil, false, 0
local initial_x=assert(tonumber(os.getenv('GRANDLEON_INITIAL_X')))
local initial_y=assert(tonumber(os.getenv('GRANDLEON_INITIAL_Y')))
local rowan_x=players==2 and 6 or 8
local actions, at={}, 60
local function queue(button)
  actions[at]=button;at=at+10
end
for i=1,math.abs(rowan_x-initial_x) do queue(rowan_x>initial_x and 0x0020 or 0x0080) end
for i=1,math.abs(5-initial_y) do queue(5>initial_y and 0x0040 or 0x0010) end
queue(0x4000)
for i=1,10-rowan_x do queue(0x0020) end
local move_at=at
queue(0x4000)
-- Wait is the last action. Wrap up from the first row so the replay also
-- works when a personal pack occupies that row.
actions[move_at+230]=0x0010
actions[move_at+240]=0x4000
for i=0,31 do actions[move_at+270+i*6]=0x0020 end
for i=0,23 do actions[move_at+480+i*6]=0x0040 end

-- Optional emulated CPU-cycle samples at the game's display-buffer swaps.
-- Keep this outside the input callback so frame holds are measured directly.
local display_address = tonumber(os.getenv('GRANDLEON_DISPLAY_ADDRESS'))
local phases = {
  {'room', move_at + 70, move_at + 220},
  {'horizontal', move_at + 270, move_at + 462},
  {'vertical', move_at + 480, move_at + 624},
}
local function phase_for_update(update)
  for _, phase in ipairs(phases) do
    if update >= phase[2] and update < phase[3] then return phase[1] end
  end
  return 'outside'
end
local deadline_record, deadline_submit, deadline_csv
local draw_sync_address = tonumber(os.getenv('GRANDLEON_DEADLINE_DRAW_SYNC'))
if draw_sync_address then
  deadline_csv = assert(io.open('/out/display-deadlines.csv', 'wb'))
  deadline_csv:write('event,update,retrace,cycle,image_tick,mode\n')
  local retrace = pointer('GRANDLEON_DEADLINE_RETRACE', 'const uint32_t*')
  local image_tick = pointer('GRANDLEON_DEADLINE_IMAGE_TICK', 'const int32_t*')
  deadline_record = function(event, mode)
    if start then
      deadline_csv:write(string.format('%s,%d,%d,%.0f,%d,%d\n', event, frame-start,
        tonumber(retrace[0]), tonumber(PCSX.getCPUCycles()), tonumber(image_tick[0]), mode or 0))
    end
  end
  local awaiting_sync, sync_return = false, nil
  local sync_returns = {}
  deadline_submit = function()
    assert(not awaiting_sync and not sync_return, 'previous submission did not reach GPU completion')
    deadline_record('submit')
    awaiting_sync = true
  end
  grandleon_clear_probe = PCSX.addBreakpoint(assert(tonumber(os.getenv('GRANDLEON_DEADLINE_CLEAR'))),
    'Exec', 4, 'Observe ordering table clear', function()
      deadline_record('clear')
      return true
    end)
  grandleon_draw_sync_probe = PCSX.addBreakpoint(draw_sync_address, 'Exec', 4,
    'Observe GPU completion after submission', function()
      local registers = PCSX.getRegisters().GPR.n
      if awaiting_sync and registers.a0 == 0 then
        awaiting_sync = false
        local address = tonumber(registers.ra)
        sync_return = address
        if not sync_returns[address] then
          sync_returns[address] = PCSX.addBreakpoint(address, 'Exec', 4,
            'Observe return from blocking GPU sync', function()
              if sync_return == address then
                deadline_record('ready')
                sync_return = nil
              end
              return true
            end)
        end
      end
      return true
    end)
end
local draw_buffer
if tonumber(os.getenv('GRANDLEON_PRESENTED_DRAW_BUFFER')) then
  draw_buffer = pointer('GRANDLEON_PRESENTED_DRAW_BUFFER', 'const int32_t*')
end
local submitted_updates, presented_update = {}, nil
local swaps
local swap_index = 0
if display_address then
  assert(PCSX.getCPUCycles, 'native cycle counter required to measure swaps')
  swaps = assert(io.open('/out/scroll-swaps.csv', 'wb'))
  swaps:write('index,phase,cycle,update\n')
  local windows = assert(io.open('/out/scroll-windows.csv', 'wb'))
  windows:write('phase,first_update,end_update\n')
  for _, phase in ipairs(phases) do
    windows:write(string.format('%s,%d,%d\n', phase[1], phase[2], phase[3]))
  end
  windows:close()
  grandleon_display_timing = PCSX.addBreakpoint(display_address, 'Exec', 4,
    'Observe display swaps', function()
      if start then
        local elapsed = frame - start
        local label = phase_for_update(elapsed)
        swaps:write(string.format('%d,%s,%.0f,%d\n', swap_index, label, tonumber(PCSX.getCPUCycles()), elapsed))
        if deadline_record then deadline_record('display', tonumber(PCSX.getRegisters().GPR.n.a1)) end
        swap_index = swap_index + 1
        if draw_buffer then
          local front = tonumber(PCSX.getRegisters().GPR.n.a0)
          assert(front == 0 or front == 1, 'invalid displayed framebuffer index')
          assert(not presented_update, 'display capture missed a framebuffer flip')
          presented_update = submitted_updates[front]
          submitted_updates[front] = nil
        end
      end
      return true
    end)
end

-- Observe calls on the same linked executable used by the display replay.
-- A function's elapsed cycles include any renderer work it calls.
local renderer_samples, renderer_hooks = {}, {}
local visibility_meshes
local entry_cycles = os.getenv('GRANDLEON_MEASURE_PS1_ENTRY_CYCLES') == '1'
local horizontal_start = phases[2][2]
local entry_start = horizontal_start - 16
for name, address in (os.getenv('GRANDLEON_RENDERER_CYCLE_SYMBOLS') or ''):gmatch('(%w[%w_]*)=(0x%x+)') do
  assert(PCSX.getCPUCycles, 'native cycle counter required to profile the renderer')
  local measure_mesh = name == 'cache_world_visibility'
  if measure_mesh and not visibility_meshes then
    visibility_meshes = assert(io.open('/out/visibility-meshes.csv', 'wb'))
    visibility_meshes:write('update,mesh,cycles\n')
  end
  local samples, returns, active = renderer_samples[name] or {}, {}, nil
  renderer_samples[name] = samples
  renderer_hooks[#renderer_hooks + 1] = PCSX.addBreakpoint(assert(tonumber(address)), 'Exec', 4,
    'Profile '..name, function()
      if not start then return true end
      local update = frame - start
      local in_phase = phase_for_update(update) ~= 'outside'
      if not in_phase and not (entry_cycles and update >= entry_start and update < horizontal_start) then
        return true
      end
      assert(not active, 'renderer function reentered before returning: '..name)
      local registers = PCSX.getRegisters().GPR.n
      local return_address = tonumber(registers.ra)
      if not returns[return_address] then
        returns[return_address] = PCSX.addBreakpoint(return_address, 'Exec', 4,
          'Profile return from '..name, function()
            if active and active.return_address == return_address then
              local cycles = tonumber(PCSX.getCPUCycles()) - active.cycle
              local sample = samples[active.update] or {calls = 0, cycles = 0}
              sample.calls = sample.calls + 1
              sample.cycles = sample.cycles + cycles
              samples[active.update] = sample
              if active.mesh then
                visibility_meshes:write(string.format('%d,0x%08x,%.0f\n', active.update, active.mesh, cycles))
              end
              active = nil
            end
            return true
          end)
      end
      active = {return_address = return_address, update = update, cycle = tonumber(PCSX.getCPUCycles())}
      -- cache_world_visibility takes the mesh as its second MIPS argument.
      if measure_mesh and in_phase then active.mesh = tonumber(registers.a1) end
      return true
    end)
end

local function write_renderer_window(file, name, first, last)
  for update = first, last do
    local sample = renderer_samples[name][update]
    if sample then
      file:write(string.format('%s,%d,%d,%.0f\n', name, update, sample.calls, sample.cycles))
    end
  end
end

local function save_renderer_cycles()
  if #renderer_hooks == 0 then return end
  local names = {}
  for name in pairs(renderer_samples) do names[#names + 1] = name end
  table.sort(names)
  local file = assert(io.open('/out/renderer-cycles.csv', 'wb'))
  local heading = 'function,update,calls,cycles\n'
  file:write(heading)
  local entry
  if entry_cycles then
    entry = assert(io.open('/out/renderer-entry-cycles.csv', 'wb'))
    entry:write(heading)
  end
  for _, name in ipairs(names) do
    for _, phase in ipairs(phases) do
      write_renderer_window(file, name, phase[2], phase[3] - 1)
    end
    if entry then write_renderer_window(entry, name, entry_start, horizontal_start - 1) end
  end
  file:close()
  if entry then entry:close() end
  if visibility_meshes then visibility_meshes:close() end
end

local packet_types
if os.getenv('GRANDLEON_MEASURE_PS1_PACKET_TYPES') == '1' then
  packet_types = assert(io.open('/out/packet-types.csv', 'wb'))
  packet_types:write('draw,update,opcode,packets,bytes\n')
end
local capture_ordered_packets = os.getenv('GRANDLEON_MEASURE_PS1_ORDERED_PACKETS') == '1'
local previous_packet_update, packet_ordinal

-- Walk nonempty DMA packets in GPU submission order. Ordering-table links
-- carry no commands. Each captured packet starts with its one-byte word count.
local function record_packets(draw, update)
  local address = bit.band(tonumber(PCSX.getRegisters().GPR.n.a0), 0xffffff)
  local ram = PCSX.getMemPtr()
  local packets, bytes = {}, {}
  local links = 0
  local ordered
  if capture_ordered_packets then
    packet_ordinal = update == previous_packet_update and packet_ordinal + 1 or 0
    previous_packet_update = update
    ordered = assert(io.open(string.format('/out/ot-%d-%d.bin', update, packet_ordinal), 'wb'))
  end
  while address ~= 0xffffff do
    assert(address < 0x200000 and address % 4 == 0, 'ordering table address')
    local words_at = ffi.cast('const uint32_t*', ram + address)
    local tag = tonumber(words_at[0])
    local words = bit.rshift(tag, 24)
    if words > 0 then
      local size = (words + 1) * 4
      assert(address + size <= 0x200000, 'DMA packet extends past main RAM')
      if ordered then assert(ordered:write(string.char(words), ffi.string(words_at + 1, words * 4))) end
      if packet_types then
        local opcode = bit.rshift(tonumber(words_at[1]), 24)
        packets[opcode] = (packets[opcode] or 0) + 1
        bytes[opcode] = (bytes[opcode] or 0) + size
      end
    end
    address = bit.band(tag, 0xffffff)
    links = links + 1
    assert(links < 20000, 'ordering table did not terminate')
  end
  if ordered then assert(ordered:close()) end
  if packet_types then
    for opcode = 0, 255 do
      if packets[opcode] then
        packet_types:write(string.format('%d,%d,%02x,%d,%d\n',
          draw, update, opcode, packets[opcode], bytes[opcode]))
      end
    end
  end
end

-- Read the actual end pointer when the complete board and UI are submitted.
-- The ELF is unchanged, so both retained and newly rendered frames count.
local submit_address = tonumber(os.getenv('GRANDLEON_DRAW_OT_ADDRESS'))
local packet_peak, packet_capacity, packet_draws = 0, 0, 0
if submit_address then
  local arena = assert(tonumber(os.getenv('GRANDLEON_PACKET_ARENA')))
  local first_free = pointer('GRANDLEON_PACKET_END_POINTER', 'const uint32_t*')
  packet_capacity = assert(tonumber(os.getenv('GRANDLEON_PACKET_CAPACITY')))
  grandleon_packet_usage = PCSX.addBreakpoint(submit_address, 'Exec', 4,
    'Observe the completed packet arena', function()
      if start then
        local used = tonumber(first_free[0]) - arena
        if used <= 0 or used > packet_capacity then
          print('MIPSYNC_PACKET_WATERMARK_FAIL used='..used..' capacity='..packet_capacity)
          PCSX.quit(1)
        else
          packet_peak = math.max(packet_peak, used)
          packet_draws = packet_draws + 1
          if deadline_submit then deadline_submit() end
          local update = frame - start
          if draw_buffer then
            local back = draw_buffer[0]
            assert(back == 0 or back == 1, 'invalid draw framebuffer index')
            -- The draw environments are indexed opposite the display environments.
            submitted_updates[1 - back] = phase_for_update(update) ~= 'outside' and update or nil
          end
          if (packet_types or capture_ordered_packets) and phase_for_update(update) ~= 'outside' then
            record_packets(packet_draws, update)
          end
        end
      end
      return true
    end)
end

local function update()
  frame=frame+1
  local held=0
  if campaign[0] ~= 5 then
    if frame % 15 == 10 then
      if campaign[0] == 1 and menu[0] ~= players-1 then held=0x0040
      elseif campaign[0] == 2 then held=0x0008
      else held=0x4000 end
    end
  elseif moment[24] ~= 0 then
    if frame % 15 == 10 then held=0x4000 end
  else
    if not start then
      assert(count==170, 'actual modular castle must have 170 roof cells')
      assert(cursor[0]==initial_x and cursor[1]==initial_y, 'actual authored army start')
      for i=0,count-1 do assert(revealed[i]==0, 'rooms must begin covered') end
      start=frame
      print('MIPSYNC_MODULAR_CASTLE_CLOSED cells=170 players='..players)
    end
    local elapsed=frame-start
    held=actions[elapsed] or 0
    if elapsed==40 then capture='closed' end
    if elapsed==move_at-1 then assert(cursor[0]==10 and cursor[1]==5, 'ordinary cursor navigation reaches the guardhouse') end
    if elapsed==move_at+220 then
      local seen=0
      for i=0,count-1 do
        local cell=tonumber(cells[i])
        local expected=math.abs(cell%32-10)+math.abs(math.floor(cell/32)-5)<=2
        assert((revealed[i]~=0)==expected, 'reveal must follow the authored radius and leave other rooms covered')
        if revealed[i]~=0 then seen=seen+1 end
      end
      assert(seen==9, 'legal guardhouse entry reveals nine local cells')
      print('MIPSYNC_MODULAR_CASTLE_PASS explored='..seen..' total=170 players='..players)
      capture='entry'
    end
    if elapsed==move_at+700 then
      assert(cursor[0]==31 and cursor[1]==23, 'larger map cursor clamps at its authored southeast corner')
      assert(camera_max_x[0]-camera_min_x[0]>=20, 'camera must actually scroll horizontally')
      assert(camera_max_z[0]-camera_min_z[0]>=12, 'camera must actually scroll vertically')
      local seen=0
      for i=0,count-1 do if revealed[i]~=0 then seen=seen+1 end end
      assert(seen==9, 'moving only the cursor must not uncover other rooms')
      print('MIPSYNC_MODULAR_SCROLL_PASS cursor=31,23 explored=9 players='..players)
      capture='far-corner'
    end
    if elapsed>=40 and elapsed<=move_at+220 and elapsed%2==0 then motion_due=true end
  end
  if deadline_record then deadline_record('update') end
  assert(frame<2000, 'castle input scenario timed out')
  PCSX.getRegisters().GPR.n.a0=held
  PCSX.getRegisters().GPR.n.a1=0
  return true
end
grandleon_room_update=PCSX.addBreakpoint(update_address,
  'Exec',4,'Authored larger castle entry',function()
    -- OpenBIOS may execute here before loading the stage.
    if update_code[0] ~= update_opcode or update_code[1] ~= update_next_opcode then return true end
    local ok,message=xpcall(update,debug.traceback)
    if not ok then print('MIPSYNC_MODULAR_CASTLE_FAIL '..message);PCSX.quit(1) end
    return true
  end)
local function capture_frame(name)
  local shot=PCSX.GPU.takeScreenShot()
  assert(shot.data.size==153600, 'complete 320 by 240 framebuffer')
  local out=Support.File.open('/out/'..name..'.bin','TRUNCATE')
  out:writeMoveSlice(shot.data); out:close()
end
grandleon_room_vsync=PCSX.Events.createEventListener('GPU::Vsync',function()
  if deadline_record then deadline_record('vsync') end
  if presented_update then
    capture_frame(string.format('presented-%03d',presented_update))
    presented_update=nil
  end
  if motion_due then
    motion_due=false
    capture_frame(string.format('frame-%04d',motion_index))
    motion_index=motion_index+1
  end
  if capture then
    capture_frame('castle-'..capture)
    local done=capture=='far-corner';capture=nil
    if done then
      if deadline_csv then deadline_csv:close() end
      if swaps then swaps:close() end
      save_renderer_cycles()
      if packet_types then packet_types:close() end
      if submit_address then
        assert(packet_draws > 0, 'packet observer must see real board submissions')
        print(string.format('MIPSYNC_PACKET_WATERMARK players=%d peak=%d capacity=%d draws=%d',
          players, packet_peak, packet_capacity, packet_draws))
      end
      PCSX.quit(0)
    end
  end
end)
