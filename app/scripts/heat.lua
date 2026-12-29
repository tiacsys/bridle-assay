-- SPDX-FileCopyrightText: 2026 TiaC Systems
-- SPDX-License-Identifier: Apache-2.0

-- Heat to 37 C and switch the heater off again.

function main()
    heater.set(37)
    wait_until(heater.reached, { timeout = 60 })
    print(heater.temperature())
end

-- Also after an error and after "script stop".
function teardown()
    heater.off()
end
