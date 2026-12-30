-- SPDX-FileCopyrightText: 2026 TiaC Systems
-- SPDX-License-Identifier: Apache-2.0

-- An own script of a program on the PC: hold the block at a temperature for a time.
params = {
    target = { 40, unit = "C", min = 30, max = 90, help = "Temperature to hold" },
    time = { 10, unit = "s", min = 1, max = 3600, help = "Time at the temperature" },
}

function main()
    heater.set(params.target)
    wait_until(heater.reached, { timeout = 60 })
    print("warm")
    sleep(params.time)
    heater.off()
end

function teardown()
    heater.off()
end
