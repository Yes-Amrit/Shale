/**
 * @file main.cpp
 * @author Amrit Raj
 * @brief Small command-line shell for trying out the Shale storage engine.
 * @version 1.0
 * @date 2026-08-21
 *
 * @copyright Copyright (c) 2026 Amrit Raj. All rights reserved.
 *
 * Usage:  shale_app [database-folder]     (default: shale_data)
 *
 *   put <key> <value>   value may contain spaces
 *   get <key>
 *   del <key>
 *   quit
 *
 * Try it: put a few keys, type quit, start it again and get them back.
 * Keys can't contain spaces. Everything else is the real engine.
 */

#include <iostream>
#include <sstream>
#include <string>

#include "db.h"

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "shale_data";
  auto db = shale::DB::open(dir);
  if (!db) {
    std::cerr << "Could not open database in '" << dir << "'\n";
    return 1;
  }
  std::cout << "Shale ready in '" << dir << "'. Commands: put, get, del, quit\n";

  std::string line;
  while (std::cout << "> " && std::getline(std::cin, line)) {
    std::istringstream words(line);
    std::string command, key;
    words >> command >> key;

    if (command == "quit" || command == "exit") {
      break;
    } else if (command == "put" && !key.empty()) {
      std::string value;
      std::getline(words >> std::ws, value);
      std::cout << (db->put(key, value) ? "OK" : "write failed") << "\n";
    } else if (command == "get" && !key.empty()) {
      std::string value;
      if (db->get(key, &value)) {
        std::cout << value << "\n";
      } else {
        std::cout << "(not found)\n";
      }
    } else if (command == "del" && !key.empty()) {
      std::cout << (db->remove(key) ? "OK" : "write failed") << "\n";
    } else if (!command.empty()) {
      std::cout << "Unknown command. Use: put <k> <v>, get <k>, del <k>, quit\n";
    }
  }

  db->close();
  return 0;
}