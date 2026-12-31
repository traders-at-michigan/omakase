#pragma once

#include <cstdint>
#include <cstdlib>
#include <optional>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <string>

#include "exchange.hpp"
#include "types.hpp"

namespace auth {
static std::unordered_map<std::string, user_t> email_ids;
//// NOLINTBEGIN (unused-function)
static std::optional<user_t> find_user(const std::string &email) {
  auto it = email_ids.find(email);
  if (it == email_ids.end()) {
    return std::nullopt;
  }
  return it->second;
}

static bool is_admin(const std::string &email) {
  const char *home = std::getenv("HOME");
  if (email.empty() || home == nullptr) {
    return false;
  }

  std::ifstream admins(std::string(home) + "/.omakase/admins.txt");
  std::string admin;
  while(admins >> admin) {
    if (admin == email) {
      return true;
    }
  }
  return false;
}

static bool is_valid_username(const std::string &username) {
  return !username.empty() && username.size() <= 20 && std::ranges::all_of(username, [](unsigned char c) {
    return std::isalnum(c) || c == '_';
  });
}

// returns error message, or nullopt if it works
static std::optional<std::string> handle_register(const std::string &email, const std::string &username, exchange_t &exchange) {
  if (email.empty()) {
    return "not logged in";
  }
  if (email_ids.contains(email)) {
    return "you already have an account";
  }
  if (!is_valid_username(username)) {
    return "Username needs to be 1-20 letters, numbers, or underscores";
  }
  for (const auto &[id, taken] : usernames) {
    if (taken == username) {
      return "Username is taken";
    }
  }
  if(exchange.num_users >= MAX_USERS) {
    return "Game is full";
  }

  user_t user = exchange.register_user();
  email_ids[email] = user;
  usernames[user] = username;
  return std::nullopt;
}
//// NOLINTEND (unused-function)

};  // namespace auth
