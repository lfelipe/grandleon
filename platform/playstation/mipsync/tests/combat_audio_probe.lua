-- Observe real cue calls and the presentation clock while the normal combat
-- probe supplies controller input. No game state or cue arguments are changed.
local ffi = require('ffi')
local cue_address = assert(tonumber(os.getenv('GRANDLEON_AUDIO_CUE_ADDRESS')))
local duration_address = assert(tonumber(os.getenv('GRANDLEON_RESULT_DURATION_ADDRESS')))
local remaining_address = assert(tonumber(os.getenv('GRANDLEON_RESULT_FRAMES_ADDRESS')))
local cursor_address = assert(tonumber(os.getenv('GRANDLEON_CURSOR_ADDRESS')))
local players_address = assert(tonumber(os.getenv('GRANDLEON_PLAYER_CURSORS_ADDRESS')))
local ai_address = assert(tonumber(os.getenv('GRANDLEON_AI_ACTIVE_ADDRESS')))
local launches, impacts = {}, {}
local function read_word(address)
  return tonumber(ffi.cast('uint32_t*', PCSX.getMemPtr() + bit.band(address, 0x1fffff))[0])
end
grandleon_combat_audio = PCSX.addBreakpoint(cue_address, 'Exec', 4, 'Combat sound timing', function()
  local cue = tonumber(PCSX.getRegisters().GPR.n.a0)
  local elapsed = read_word(duration_address) - read_word(remaining_address)
  if cue >= 16 and cue <= 20 then
    launches[#launches + 1] = elapsed
  elseif cue == 7 or cue == 9 or cue == 10 then
    impacts[#impacts + 1] = elapsed
  end
  return true
end)
local quit = PCSX.quit
PCSX.quit = function(code)
  if code ~= 0 then return quit(code) end
  assert(#launches >= 2 and #impacts >= 2, string.format(
      'attack and counterattack must both play (launches=%d, impacts=%d)',
      #launches, #impacts))
  local board = os.getenv('GRANDLEON_PROBE_VIEW')
  board = board == 'board' or board == 'reduced'
  assert(launches[1] == (board and 0 or 28) and impacts[1] == (board and 8 or 37), 'first attack audio is out of phase')
  assert(launches[2] == (board and 24 or 68) and impacts[2] == (board and 32 or 77), 'counterattack audio is out of phase')
  print(string.format('MIPSYNC_COMBAT_AUDIO_PASS launch=%d impact=%d counter_launch=%d counter_impact=%d',
                      launches[1], impacts[1], launches[2], impacts[2]))
  local cursor = ffi.cast('int16_t*', PCSX.getMemPtr() + bit.band(cursor_address, 0x1fffff))
  local players = ffi.cast('int16_t*', PCSX.getMemPtr() + bit.band(players_address, 0x1fffff))
  local ai = ffi.cast('uint8_t*', PCSX.getMemPtr() + bit.band(ai_address, 0x1fffff))
  assert(ai[0] == 0, 'the opposing turn must finish before checking the camera')
  assert(cursor[0] == players[2] and cursor[1] == players[3],
         'the camera must return to the last active player after the opposing turn')
  print(string.format('MIPSYNC_PLAYER_CAMERA_PASS player=2 x=%d y=%d', cursor[0], cursor[1]))
  quit(code)
end
dofile('/probe/combat_probe.lua')
