/* sv_drive.h is code that compiles inside a plugin. A plugin may have globals with common names, and a parameter or a
 * local of the helper with the same name hides it: MSVC warns (C4459), and /W4 /WX stops the build of the plugin. This file
 * declares such globals before the header, and it is part of sv-drive-test, which builds with /W4 /WX. */
int drive, config, read, write, owner, driver, car, point, ahead, steer, player, body, result, status, state, values;
int flags, parts, distance, speed, target, velocity, human, object, game, host, self, change, r, length, none;

#include "sv_drive.h"

int sdk_drive_names(void)
{
    return drive + config + read + write + owner + driver + car + point + ahead + steer + player + body + result + status +
        state + values + flags + parts + distance + speed + target + velocity + human + object + game + host + self + change +
        r + length + none;
}
