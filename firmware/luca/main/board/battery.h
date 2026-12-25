// What little can be seen of the battery; see low_battery.h.
#pragma once

// A pin that is held up by the supply, in millivolts; far too high until the
// supply gives way. 0: no reading, as Wi-Fi was using the converter.
int board_supply_mv(void);
