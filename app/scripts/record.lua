-- SPDX-FileCopyrightText: 2026 TiaC Systems
-- SPDX-License-Identifier: Apache-2.0

-- Record the analog signals for one minute.

local DURATION = 60 -- s

function main()
    print("fluid: " .. tostring(measure.fluid()))
    measure.start(DURATION) -- returns at once
    wait_until(measure.finished, { timeout = DURATION + 5 })
    print("recorded, missing samples: " .. measure.missed())
end

-- Also after an error and after "script stop".
function teardown()
    measure.stop()
end
