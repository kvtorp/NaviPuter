//
// Files to and from the device over Serial, for development only (NAVIPUTER_SERIAL_KEYS): a file made on the PC put on
// the card without taking the card out, a file of the device read back. tools/serial_files.py is the PC's side
//

#ifndef NAVIPUTER_SERIAL_FILES_H
#define NAVIPUTER_SERIAL_FILES_H

#include <stddef.h>

/*
 * One command, read from Serial after the command character (0x10, which the keyboard hands over), and carried out
 * before anything else runs. Each is a line; the device answers in lines starting "FILE ", straight to Serial whatever
 * the logging destination, and logs the outcome:
 *
 *     PUT <path> <size> <crc32>   "FILE READY <window>", then the file in numbered lines of base64, "<n> <base64>",
 *                                 as many as the window ahead of the answers; each answered "FILE ACK <bytes so
 *                                 far>", or "FILE AGAIN <n>" for one garbled or missing, from which the PC sends
 *                                 again. Written to <path>.part, its size and CRC-32 (zlib's, in hex) checked, then
 *                                 renamed to <path>, replacing what was there. The folder is made if missing.
 *                                 "FILE OK" or "FILE ERROR"
 *     RM <path>                   the file removed: "FILE OK" or "FILE ERROR"
 *     GET <path>                  "FILE BEGIN <size>", the file in numbered lines of base64, "<n> <base64>",
 *                                 each sent once the PC has answered the one before with A, or sent again for R,
 *                                 then "FILE END <crc32>"
 *     LS <folder>                 "FILE ENTRY <name> <size>" for each, a folder's size -1, then "FILE END"
 *     SAY [text]                  the text shown large, to call the user to the device, such as LOAD SD; ATTENTION
 *                                 without one; | starts a new line. "FILE OK said", or "FILE ERROR" if the start set
 *                                 nothing to show it
 *     CALL [text]                 the same, with a beep at each flash: the PC decides, by its clock, when sound may
 *                                 wake no one
 *
 * The paths are the device's: /sd/... for the card, /flash/... for the flash. A line not answered in 10 s ends the
 * command, and a file being put is then removed
 */
void serial_file_command();

// What shows SAY's text; without it, SAY answers an error
void serial_files_on_say(void (*say)(const char *text, bool sound));

#endif //NAVIPUTER_SERIAL_FILES_H
