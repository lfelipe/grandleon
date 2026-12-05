-- Exercise actual digital and analog packets, leaving the game's edge detection,
-- physical-to-board mapping and runtime update arguments intact. Use ordinary
-- Confirm taps to reach the direct Deepwood fixture's settled board.
local ffi = require('ffi')
local raw = assert(tonumber(os.getenv('GRANDLEON_PAD_BUFFER_ADDRESS')))
local update = assert(tonumber(os.getenv('GRANDLEON_UPDATE_ADDRESS')))
local ui = assert(tonumber(os.getenv('GRANDLEON_UI_ADDRESS')))
local cursor_address = assert(tonumber(os.getenv('GRANDLEON_CURSOR_ADDRESS')))
local packet = PCSX.getMemPtr() + bit.band(raw, 0x1fffff)
local cursor = ffi.cast('int16_t*', PCSX.getMemPtr() + bit.band(cursor_address, 0x1fffff))
local updates, frame, initial_x, initial_y = 0, nil, nil, nil
local mode, ready_updates, ui_output, ui_return = nil, 0, nil, nil
local returns = {}
local taps = {[100]=0x0020,[120]=0x0010,[280]=0x0080,[281]=0x0080,[293]=0x0080}
local checks = {
  [105]={1,0,'digital right'}, [125]={1,1,'digital up'},
  [145]={1,0,'analog down'}, [165]={0,0,'analog left'},
  [185]={0,1,'analog up'}, [205]={1,1,'analog right'},
  [236]={1,1,'held stick ignored after reconnect'}, [262]={2,1,'fresh stick edge after reconnect'},
  [283]={2,1,'held button ignored after reconnect'}, [295]={1,1,'fresh button edge after reconnect'},
}
PCSX.addBreakpoint(ui, 'Exec', 4, 'Observe real opening and board modes', function()
  local registers = PCSX.getRegisters().GPR.n
  ui_output, ui_return = tonumber(registers.a0), tonumber(registers.ra)
  if not returns[ui_return] then
    local address = ui_return
    returns[address] = PCSX.addBreakpoint(address, 'Exec', 4, 'Read completed UI mode', function()
      if address == ui_return then
        mode = ffi.cast('const uint8_t*', PCSX.getMemPtr() + bit.band(ui_output, 0x1fffff))[0]
        ui_return = nil
      end
      return true
    end)
  end
  return true
end)
PCSX.addBreakpoint(raw, 'Read', 1, 'Physical controller packets', function()
  local game_frame = frame or 0
  local held = taps[game_frame] or 0
  if not frame and (mode == 13 or mode == 23) and updates % 16 == 0 then held = 0x4000 end
  local buttons = bit.band(bit.bnot(held), 0xffff)
  local unplugged = game_frame >= 225 and game_frame <= 229 or game_frame >= 273 and game_frame <= 279
  packet[0] = unplugged and 0xff or 0
  packet[1] = game_frame >= 130 and game_frame < 273 and 0x73 or 0x41
  packet[2] = bit.band(buttons, 255)
  packet[3] = bit.rshift(buttons, 8)
  packet[4], packet[5], packet[6], packet[7] = 128, 128, 128, 128
  if game_frame >= 140 and game_frame <= 143 then packet[7] = 255 end
  if game_frame >= 160 and game_frame <= 163 then packet[6] = 0 end
  if game_frame >= 180 and game_frame <= 183 then packet[7] = 0 end
  if game_frame >= 200 and game_frame <= 203 then packet[6] = 255 end
  if game_frame >= 230 and game_frame <= 239 or game_frame >= 255 and game_frame <= 259 then packet[6] = 255 end
  return true
end)
PCSX.addBreakpoint(update, 'Exec', 4, 'Physical controller assertions', function()
  updates = updates + 1
  assert(updates < 900, 'direct Deepwood never reached the controller checks')
  if not frame then
    ready_updates = mode == 0 and ready_updates + 1 or 0
    if ready_updates >= 12 then frame = 0 end
    return true
  end
  if frame == 90 then initial_x, initial_y = tonumber(cursor[0]), tonumber(cursor[1]) end
  local check = checks[frame]
  if check then
    assert(initial_x and initial_y, 'missing initial board cursor')
    assert(cursor[0] == initial_x + check[1] and cursor[1] == initial_y + check[2],
           check[3] .. ' must move one projected-board cell, including held-stick edge handling')
    print('MIPSYNC_PHYSICAL_CONTROL_PASS ' .. check[3])
  end
  if frame >= 305 then
    print('MIPSYNC_PHYSICAL_CONTROLLER_PASS digital=2 analog=4 reconnect=2')
    PCSX.quit(0)
  end
  frame = frame + 1
  return true
end)
