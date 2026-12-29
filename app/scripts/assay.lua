-- SPDX-FileCopyrightText: 2026 TiaC Systems
-- SPDX-License-Identifier: Apache-2.0

-- The first assay: warm up, incubate, cool down.

local WARM = 37
local COLD = 30
local INCUBATE = 10

function setup()
    print("start at " .. heater.temperature() .. " C")
end

function main()
    heater.set(WARM)
    wait_until(heater.reached, { timeout = 60 })
    print("warm: " .. heater.temperature() .. " C")

    sleep(INCUBATE)

    heater.off()
    wait_until(function()
        return heater.temperature() < COLD
    end, { timeout = 300 })
    print("cold: " .. heater.temperature() .. " C")
end

-- Also after an error and after "script stop".
function teardown()
    heater.off()
end
