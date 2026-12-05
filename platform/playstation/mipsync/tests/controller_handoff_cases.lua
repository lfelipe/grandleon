-- SPDX-License-Identifier: MIT
-- Input comes from raw pad packets. Observe the delivered edges and the UI
-- separately so a quiet menu cannot hide an incorrectly delivered press.
return function(ui, buttons, ptr)
    local neutral = {}
    local unplugged = {unplugged=true}
    local function held(button, stick)
        return {button=button, stick=stick}
    end
    local analog_neutral = held(0, 128)
    local function mode(expected, menu)
        return function(state)
            assert(state and state.mode == expected, 'unexpected screen after controller input')
            if menu then assert(state.pause == menu, 'unexpected pause menu row') end
        end
    end

    local cases = {
        pause = {
            {neutral, held(buttons.start), 0, buttons.start, mode(ui.pause, 0)},
            {held(buttons.down), unplugged, buttons.down, 0, mode(ui.pause, 0)},
            {neutral, held(buttons.cross, 255), 0, 0, mode(ui.pause, 0)},
            {neutral, held(0, 255), 0, 0, mode(ui.pause, 0)},
            {neutral, analog_neutral, 0, 0, mode(ui.pause, 0)},
            {neutral, held(buttons.down, 128), 0, buttons.down, mode(ui.pause, 1)},
            {neutral, held(buttons.circle, 128), 0, buttons.circle, mode(ui.browse)},
        },
        aftermath = {
            {unplugged, held(buttons.cross), 0, buttons.cross, mode(ui.aftermath)},
            {held(buttons.cross), neutral, 0, 0, mode(ui.aftermath)},
            {neutral, neutral, 0, 0, mode(ui.aftermath)},
            {held(buttons.cross), neutral, buttons.cross, 0, mode(ui.objective), next_stage=true},
        },
    }

    local completed = {}
    local current, rows, index, started, edges, arrived
    local function start(name, sequence)
        current, rows, index, started = name, sequence, 1, nil
    end

    local function deployment(stage)
        local cursors = ptr(stage.cursors, 'const int16_t*')
        local first_x, first_y = cursors[0], cursors[1]
        local second_x, second_y = cursors[2], cursors[3]
        local delta = second_x > 0 and -1 or 1
        local direction = delta < 0 and buttons.left or buttons.right
        local function preserve_ownership(state)
            mode(ui.deployment)(state)
            assert(cursors[0] == first_x and cursors[1] == first_y, 'seat one lost its deployment cursor')
            assert(cursors[2] == second_x + delta and cursors[3] == second_y,
                'seat two could not move its own deployment cursor')
        end
        return {
            {unplugged, held(direction), 0, direction, preserve_ownership},
            {held(buttons.start, 0), neutral, 0, 0, preserve_ownership},
            {held(buttons.start, 128), neutral, 0, 0, preserve_ownership},
            {analog_neutral, neutral, 0, 0, preserve_ownership},
            {held(buttons.start, 128), neutral, buttons.start, 0, function(state)
                assert(state and state.mode == ui.browse, 'fresh Start did not begin the battle')
            end},
        }
    end

    local function advance(frame, state, stage, first, second, held_buttons)
        local row = rows and rows[index]
        if row and started then
            local incoming = {first, second}
            for player=1,2 do
                local expected = row[player+2]
                assert(incoming[player] == 0 or (incoming[player] == expected and not edges[player]),
                    string.format('%s step %d delivered unexpected input %#x for seat %d (expected %#x, seen %s)',
                        current, index, incoming[player], player, expected, tostring(edges[player])))
                if incoming[player] ~= 0 then edges[player] = true end
            end
            -- Keep Confirm physically held through the next executable's first polls.
            local sampled_since = started
            if row.next_stage then
                if not arrived and stage.merchant and state and state.stage == stage then arrived = frame end
                sampled_since = arrived
            end
            if sampled_since and frame-sampled_since >= 12 then
                assert(edges[1] == (row[3] ~= 0) and edges[2] == (row[4] ~= 0),
                    current .. ' input step ' .. index .. ' lost an expected edge')
                row[5](state)
                index, started, arrived = index+1, nil, nil
                row = rows[index]
                if not row then
                    print('PS1_CONTROLLER_HANDOFF_PASS screen=' .. current)
                    completed[current] = true
                    current, rows = nil, nil
                    return true, completed.deployment and completed.pause and completed.aftermath
                end
            end
        elseif state and state.stage==stage then
            if not completed.pause and not stage.merchant and state.mode == ui.browse then
                start('pause', cases.pause)
            elseif not completed.aftermath and not stage.merchant and state.mode == ui.aftermath then
                start('aftermath', cases.aftermath)
            elseif not completed.deployment and stage.merchant and state.mode == ui.deployment then
                start('deployment', deployment(stage))
            end
            row = rows and rows[index]
        end
        if not row then return false end
        if not started then started, edges = frame, {false,false} end
        held_buttons[1], held_buttons[2] = row[1].button or 0, row[2].button or 0
        return true
    end

    return {
        advance=advance,
        sample=function(player) return rows and rows[index][player] end,
    }
end
