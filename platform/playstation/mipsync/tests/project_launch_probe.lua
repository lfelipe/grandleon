local update_address = assert(tonumber(os.getenv('GRANDLEON_UPDATE_ADDRESS')),
                              'GRANDLEON_UPDATE_ADDRESS is required')
local mode = os.getenv('GRANDLEON_PROJECT_MODE') or 'one'
local frame = 0
local demo = {}

if mode == 'one' then
  local ffi = require('ffi')
  local addresses = assert(os.getenv('GRANDLEON_DEMO_REPLAY_ADDRESSES'))
  for address in addresses:gmatch('%S+') do
    local memory = PCSX.getMemPtr() + bit.band(assert(tonumber(address)), 0x1fffff)
    demo[#demo + 1] = memory
  end
  assert(#demo == 6)
  demo[3] = ffi.cast('const int16_t*', demo[3]) -- Cursor x.
  demo[5] = ffi.cast('const uint32_t*', demo[5]) -- Combat presentation frames remaining.
end

local confirm, left, right = 0x4000, 0x0080, 0x0020
local browse, move, battle, aftermath = 0, 1, 5, 6 -- Game bridge modes.
local last_screen, victories = 0, 0

local function replay_demo()
  local screen, menu, x, enemy_turn, result, victory =
      demo[1][0], demo[2][0], demo[3][0], demo[4][0], demo[5][0], demo[6][0]
  if screen == aftermath and last_screen ~= aftermath then
    if victory == 0 then
      print('MIPSYNC_PROJECT_REPLAY_FAIL demo was lost')
      PCSX.quit(1)
      return 0
    end
    victories = victories + 1
    if victories == 2 then
      print('MIPSYNC_PROJECT_REPLAY_PASS victories=2')
      PCSX.quit(0)
      return 0
    end
  end
  last_screen = screen
  if frame >= 1500 then
    print('MIPSYNC_PROJECT_REPLAY_FAIL timed out after ' .. victories .. ' victories')
    PCSX.quit(1)
    return 0
  end
  if frame % 6 ~= 0 then return 0 end
  if screen ~= battle then return confirm end -- Rewards, ending, New Game, Play.
  if enemy_turn ~= 0 or result ~= 0 then return 0 end
  if menu == browse and x == 2 then return left end -- Return from the target to the rider.
  if menu == move and x == 0 then return right end -- Bring the rider into range.
  return confirm
end

local function update()
  frame = frame + 1
  local held = 0
  if mode == 'one' then
    if frame == 30 then
      held = confirm -- New Game.
    elseif frame == 70 then
      -- A fixed one-player encounter must already be at its objective screen.
      -- If a player-count chooser was inserted, this press is consumed there
      -- and the next update detects that the battle did not open.
      held = confirm
    elseif frame == 71 and demo[1][0] ~= battle then
      print('MIPSYNC_PROJECT_REPLAY_FAIL New Game and Play did not open the battle')
      PCSX.quit(1)
    elseif frame > 71 then
      held = replay_demo()
    end
  else
    if frame == 30 then
      held = 0x4000 -- New Game opens the authored player-count chooser.
    elseif frame == 50 then
      held = 0x0040 -- Select 2 Players.
    elseif frame == 70 or frame == 100 or frame == 130 or
           frame == 160 or frame == 190 then
      held = 0x4000 -- Confirm players, all three authored prologue lines, and objective.
    end
  end
  PCSX.getRegisters().GPR.n.a0 = held
  PCSX.getRegisters().GPR.n.a1 = 0
  if held ~= 0 then
    print(string.format('MIPSYNC_PROJECT_INPUT frame=%d held=%04x', frame, held))
  end
  if mode ~= 'one' and frame >= 240 then PCSX.quit(0) end
  return true
end

grandleon_project_update = PCSX.addBreakpoint(
    update_address, 'Exec', 4, 'Grandleon project launch', update)

print(string.format('MIPSYNC_PROJECT_PROBE_READY mode=%s update=%08x',
                    mode, update_address))
