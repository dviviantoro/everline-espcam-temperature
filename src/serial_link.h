#pragma once

// USB serial protocol for the browser viewer (web/viewer.js).
//
//   S, M, L, X  -> one frame: 320x240, 640x480, 800x600 or the largest size
//                  "#JPG <command> <length> <byte sum>\n" + raw JPEG
//                  "#ERR <command> <reason>\n" if there is no frame
//   T           -> "#TEMP <object> <ambient>\n" or "#TEMP none\n"
//
// Returns false if the character is not one of these commands.
bool serialLinkCommand(int command);
