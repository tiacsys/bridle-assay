-- SPDX-FileCopyrightText: 2026 TiaC Systems
-- SPDX-License-Identifier: Apache-2.0

-- Warm up and draw 5 ml of reagent at the same time.

local function warm_up()
    heater.set(37)
    wait_until(heater.reached, { timeout = 60 })
end

local function fill()
    pump.home()
    wait_until(pump.finished, { timeout = 60 })
    pump.move(5)
    wait_until(pump.finished, { timeout = 60 })
end

function main()
    parallel(warm_up, fill)
    print(heater.temperature(), pump.volume())
end

-- Also after an error and after "script stop".
function teardown()
    pump.stop()
    heater.off()
end
