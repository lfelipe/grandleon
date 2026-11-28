-- Direct current Twin Gate co-op fixture with its authored pt-BR catalog first.
-- The 103-glyph opening line must retain its speaker until its second page.
-- This observes state and supplies ordinary player-two inputs.
local ffi = require('ffi')
local update = assert(tonumber(os.getenv('GRANDLEON_UPDATE_ADDRESS')))
local function memory(name)
  return PCSX.getMemPtr() + bit.band(assert(tonumber(os.getenv(name))), 0x1fffff)
end
local state = memory('GRANDLEON_MOMENT_ADDRESS')
local words = ffi.cast('uint32_t*', state)
local mode = memory('GRANDLEON_INPUT_MODE_ADDRESS')
local pause_row = ffi.cast('uint32_t*', memory('GRANDLEON_PAUSE_ROW_ADDRESS'))
local settings_row = ffi.cast('uint32_t*', memory('GRANDLEON_SETTINGS_ROW_ADDRESS'))
local down, confirm, back, start = 0x0040, 0x4000, 0x2000, 0x0008
-- InputMode values from game_bridge.cpp.
local browse, pause, help, settings = 0, 7, 8, 9
-- {P1 input, P2 input, expected screen, optional expected row}
local pause_steps = {
  {0, start, pause, 0},
  {down, 0, pause, 0},
  {0, down, pause, 1},
  {0, confirm, help},
  {back, 0, help},
  {0, back, pause, 1},
  {0, down, pause, 2},
  {0, confirm, settings, 0},
  {down, 0, settings, 0},
  {0, down, settings, 1},
  {back, 0, settings, 1},
  {0, back, pause, 2},
  {start, 0, pause, 2},
  {0, start, browse},
  {start, start, pause, 0},
  {0, back, pause, 0},
  {back, 0, browse},
}
local frame = 0
local first_offset
local capture
PCSX.addBreakpoint(update, 'Exec', 4, 'Authored translated dialogue pagination', function()
  frame = frame + 1
  local first = frame == 2 and confirm or 0 -- Skip the board overview.
  local second = frame == 30 and confirm or frame == 50 and start or 0
  if frame > 51 and frame < 80 and state[24] ~= 0 and frame % 3 == 0 then
    second = confirm
  end
  if frame == 20 then
    assert(state[24] == 1 and words[4] == 0 and words[5] == 0, 'expected first authored speaker/page')
    capture = 'dialogue-page-one'
  end
  if frame == 31 then
    assert(words[4] == 0 and words[5] > 0 and state[24] == 1,
           'P2 Confirm must show the remaining text before changing speaker')
    first_offset = tonumber(words[5])
  end
  if frame == 40 then capture = 'dialogue-page-two' end
  if frame == 51 then
    assert(words[4] == 1 and words[5] == 0 and state[24] == 1,
           'P2 Start on the final text page must advance the speaker')
    print('MIPSYNC_DIALOGUE_PAGING_PASS same_speaker_offset=' .. first_offset .. ' next_line=1')
  end
  if frame == 80 then
    assert(state[24] == 0 and mode[0] == browse, 'expected the co-op board after dialogue')
  end
  if frame >= 80 then
    local step = math.floor((frame - 80) / 2) + 1
    local expected = pause_steps[step]
    if expected then
      if frame % 2 == 0 then
        first, second = expected[1], expected[2]
      else
        assert(mode[0] == expected[3], 'wrong battle menu screen after pause step ' .. step)
        local row = mode[0] == settings and settings_row or pause_row
        assert(expected[4] == nil or row[0] == expected[4], 'wrong menu row after pause step ' .. step)
      end
    else
      print('MIPSYNC_COOP_PAUSE_PASS')
      PCSX.quit(0)
    end
  end
  PCSX.getRegisters().GPR.n.a0 = first
  PCSX.getRegisters().GPR.n.a1 = second
  return true
end)
PCSX.Events.createEventListener('GPU::Vsync', function()
  if not capture then return end
  local shot = PCSX.GPU.takeScreenShot()
  local output = Support.File.open('/out/' .. capture .. '.bin', 'TRUNCATE')
  output:writeMoveSlice(shot.data)
  output:close()
  capture = nil
end)
