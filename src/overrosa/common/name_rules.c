/* The rule for a file name that the game builds a path from.
 *
 * It is in its own file so that the code that checks an offer (offer.c) and a test program can use
 * it without the file lists of the game.
 */
#include "files.h"

#include <string.h>

#ifdef _WIN32
#define name_stricmp _strnicmp
#else
#include <strings.h>
#define name_stricmp strncasecmp
#endif

#define NAME_SIZE 64

/* Say if a name is safe to put in a file path of the data folder. The name has letters, digits,
 * underscore, minus, dot and space. It does not start or end with a dot or a space, has no two
 * dots, and is not the name of a Windows device (CON, NUL, COM1 and so on, with any extension). */
int sr_name_ok(const char *name)
{
    static const char *const devices[] = {"con", "prn", "aux", "nul"};
    size_t length, base, i, k;

    if (name == NULL)
        return 0;
    length = strnlen(name, NAME_SIZE);
    if (length == 0 || length >= NAME_SIZE)
        return 0;
    for (i = 0; i < length; i++) {
        unsigned char c = (unsigned char)name[i];
        int plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');

        if (!plain && c != '_' && c != '-' && c != '.' && c != ' ')
            return 0;
    }
    if (name[0] == '.' || name[0] == ' ' || name[length - 1] == '.' || name[length - 1] == ' ' ||
        strstr(name, "..") != NULL)
        return 0;
    for (base = 0; base < length && name[base] != '.'; base++)
        ;
    while (base > 0 && name[base - 1] == ' ')
        base--;
    for (k = 0; k < sizeof devices / sizeof devices[0]; k++)
        if (base == 3 && name_stricmp(name, devices[k], 3) == 0)
            return 0;
    if (base == 4 && (name_stricmp(name, "com", 3) == 0 || name_stricmp(name, "lpt", 3) == 0) &&
        name[3] >= '1' && name[3] <= '9')
        return 0;
    return 1;
}
