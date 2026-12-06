//
// Files in memory, at /ram/: a medium to build a file on that is made by many changes in its middle, such as an
// index, before it is written out in a row where it belongs. On the flash, LittleFS rewrites the rest of a file for
// every change in its middle; in memory a change costs nothing. Memory is taken in blocks as a file grows, so no large
// block of memory is needed, and given back by ram_files_end(). On the PC, /ram/ is a folder of the card's copy
//

#ifndef NAVIPUTER_RAM_FILES_H
#define NAVIPUTER_RAM_FILES_H

// The folder of the files in memory; a file there is opened, read, written and deleted as on any medium
constexpr const char *RAM_FOLDER = "/ram";

// Makes the files in memory usable, the first time by mounting them. False if they cannot be
bool ram_files_begin();

// Whether a write has found no memory since ram_files_begin(): what was written since then is not whole
bool ram_files_out_of_memory();

// For the self test: ram_files_begin() refuses while refused, as if there were no memory to build in
void ram_files_refuse(bool refused);

/*
 * Every file in memory deleted, and its memory given back; descriptors still open are closed. Returns false if a write
 * found no memory since ram_files_begin()
 */
bool ram_files_end();

#endif //NAVIPUTER_RAM_FILES_H
