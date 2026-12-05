-- SPDX-License-Identifier: MIT
-- Reach the actual campaign board through ordinary controller input before
-- running the Bell Orchard combat sequence. Read the UI's normal completed
-- calls; never invoke it or write campaign, inventory, camera or save state.
local ffi, bit = require('ffi'), require('bit')
local menu_address = assert(grandleon_campaign_menu_address)
local update_address = assert(tonumber(os.getenv('GRANDLEON_UPDATE_ADDRESS')))
local add_breakpoint = PCSX.addBreakpoint
local view = os.getenv('GRANDLEON_PROBE_VIEW') or 'close'
local options = (view == 'close' or grandleon_multi_target) and {} or view == 'board' and {0x4000, 0x2000}
    or view == 'reduced-close' and {0x10, 0x10, 0x4000, 0x2000}
    or {0x4000, 0x10, 0x10, 0x4000, 0x2000}
local option_step, area_confirmed = 0, false
local boot_frame, next_input, started = 0, 20, false
local observed, settled, output, returning = nil, false, nil, nil
local overview_fields = 0
local quit_overview = PCSX.quit
grandleon_overview_capture = PCSX.Events.createEventListener('GPU::Vsync', function()
  if observed == 23 and overview_fields < 8 then
    overview_fields = overview_fields + 1
    if overview_fields == 8 then
      local shot = PCSX.GPU.takeScreenShot()
      local file = Support.File.open('/out/mipsync-opening-map.bin', 'TRUNCATE')
      file:writeMoveSlice(shot.data)
      file:close()
      if grandleon_opening_map_only then quit_overview(0) end
    end
  end
end)
local function read(address, kind)
  return tonumber(ffi.cast(kind, PCSX.getMemPtr() + bit.band(address, 0x1fffff))[0])
end
local function game_loaded()
  local words = assert(grandleon_project_update_words)
  return read(update_address, 'const uint32_t*') == words[1] and
         read(update_address + 4, 'const uint32_t*') == words[2]
end
grandleon_project_ui_returns = {}
-- Accelerate the opening attack through its counter, then cancel the remaining
-- recovery. Only the physical controller packet and a normal button edge are supplied.
local playback_previous, playback_fast, playback_skip, playback_done = nil, false, false, false
local remaining_address = tonumber(os.getenv('GRANDLEON_RESULT_FRAMES_ADDRESS'))
local duration_address = tonumber(os.getenv('GRANDLEON_RESULT_DURATION_ADDRESS'))
local impacts, board_updates = {}, 0
local beat_x = {}
if grandleon_playback_pad then
  local packet = PCSX.getMemPtr() + bit.band(grandleon_playback_pad, 0x1fffff)
  grandleon_playback_input = add_breakpoint(grandleon_playback_pad, 'Read', 1, 'Hold physical R1', function()
    if started and not playback_done then
      local remaining = read(remaining_address, 'const uint32_t*')
      if remaining > 0 then
        packet[0], packet[1], packet[2], packet[3] = 0, 0x41, 0xff, 0xf7
      end
    end
    return true
  end)
end
grandleon_project_ui_entry = add_breakpoint(grandleon_project_ui_address, 'Exec', 4,
  'Observe real campaign UI', function()
    if not game_loaded() then return true end
    local regs = PCSX.getRegisters().GPR.n
    output, returning = tonumber(regs.a0), tonumber(regs.ra)
    if not grandleon_project_ui_returns[returning] then
      local address = returning
      grandleon_project_ui_returns[address] = add_breakpoint(address, 'Exec', 4,
        'Read completed campaign UI', function()
          if returning == address then
            observed = read(output, 'const uint8_t*')
            settled = read(output + grandleon_project_settled_offset, 'const uint8_t*') ~= 0
            local offsets = grandleon_project_area_offsets
            if offsets and observed == 4 and settled and not area_confirmed then
              local boundary = read(output + offsets[1], 'const uint16_t*')
              local targets = read(output + offsets[2], 'const uint8_t*')
              local centred = read(output + offsets[3], 'const uint8_t*')
              if grandleon_multi_target and targets >= 5 then
                area_confirmed = true
                print('MIPSYNC_MULTI_PREVIEW_PASS targets=' .. targets)
              elseif boundary == 4 and targets == 1 and centred == 0 then
                area_confirmed = true
                print('MIPSYNC_AREA_PREVIEW_PASS boundary=4 targets=1 empty_centre=1')
              end
            end
            returning = nil
          end
          return true
        end)
    end
    return true
  end)
PCSX.addBreakpoint = function(address, kind, size, label, callback)
  if address ~= update_address or label ~= 'Grandleon combat/action probe' then
    return add_breakpoint(address, kind, size, label, callback)
  end
  return add_breakpoint(address, kind, size, label, function()
    if not game_loaded() then return true end
    if started then
      local result = callback()
      board_updates = board_updates + 1
      if grandleon_camera_x and board_updates < 440 then
        local remaining = read(remaining_address, 'const uint32_t*')
        local age = read(duration_address, 'const uint32_t*') - remaining
        if remaining > 0 and (age == 42 or age == 82 or age == 116) then
          local x = read(grandleon_camera_x, 'const int32_t*')
          local fov = read(grandleon_camera_fov, 'const int32_t*') / 65536
          print(string.format('MIPSYNC_CAMERA_BEAT age=%d x=%d fov=%.2f', age, x, fov))
          local still = view == 'reduced-close'
          assert(fov == ((still or age == 116) and 45 or 41), 'unexpected close camera lens')
          beat_x[age] = x
          if age == 116 then
            assert(still and beat_x[42] == x and beat_x[82] == x or
                   not still and beat_x[42] > x and x > beat_x[82], 'unexpected receiving side')
            print('MIPSYNC_CAMERA_BEATS_PASS')
          end
        end
      end
      local remaining = grandleon_multi_target and read(remaining_address, 'const uint32_t*')
      if grandleon_multi_target and board_updates > 550 and board_updates < 950 and
         (remaining == 50 or remaining == 20) and
         remaining == read(duration_address, 'const uint32_t*') then
        local id = read(grandleon_multi_target, 'const uint32_t*')
        impacts[id] = remaining
        local full, secondary = 0, 0
        for _, ticks in pairs(impacts) do
          if ticks == 50 then full = full + 1 else secondary = secondary + 1 end
        end
        if full == 1 and secondary == 5 then print('MIPSYNC_MULTI_RESULT_PASS targets=6') end
      end
      if grandleon_playback_pad and not playback_done then
        local remaining = read(remaining_address, 'const uint32_t*')
        if playback_previous and playback_previous - remaining == 3 then playback_fast = true end
        if playback_skip then
          assert(remaining == 0 and playback_fast, 'skip must finish an accelerated exchange on the next update')
          print('MIPSYNC_PLAYBACK_PASS fast=3 skip=1')
          playback_done = true
        elseif remaining > 1 and remaining < 10 then
          PCSX.getRegisters().GPR.n.a0 = 0x2000
          playback_skip = true
        end
        playback_previous = remaining
      end
      return result
    end
    if observed == 0 and settled then
      started = true
      print('MIPSYNC_PROJECT_COMBAT_STARTED ordinary_campaign=1')
      return callback()
    end
    boot_frame = boot_frame + 1
    assert(boot_frame < 1800, 'normal campaign did not reach its first board')
    local held = 0
    if observed and boot_frame >= next_input then
      local row = read(menu_address, 'const uint32_t*')
      if observed == 14 and option_step < #options then
        held = row == 0 and 0x10 or 0x4000 -- Wrap to Settings.
      elseif observed == 21 and option_step < #options then
        option_step = option_step + 1
        held = options[option_step]
      elseif observed == 14 then held = row == 0 and 0x4000 or 0x10 -- New Game.
      elseif observed == 15 then held = row == 1 and 0x4000 or 0x40 -- 2P.
      elseif observed == 22 then held = 0x1000 -- Keep the authored name.
      elseif observed == 16 or observed == 17 or observed == 13 then held = 0x4000 -- One real page.
      elseif observed ~= 0 and observed ~= 23 then error('unexpected campaign UI before battle: '..observed) end
      next_input = boot_frame + 10
    end
    PCSX.getRegisters().GPR.n.a0 = held
    PCSX.getRegisters().GPR.n.a1 = 0
    return true
  end)
end
