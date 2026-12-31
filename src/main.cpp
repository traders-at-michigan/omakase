#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <atomic>
#include <cstdlib>

#include <glaze/glaze.hpp>
#include "App.h"
#include "glaze/json/read.hpp"

#include "auth.hpp"
#include "exchange.hpp"
#include "logging.hpp"
#include "types.hpp"

// API endpoints
const std::string STATE_URL = "/api/state";
const std::string REGISTER_URL = "/api/register";
const std::string ME_URL = "/api/me";
const std::string LEADERBOARD_URL = "/api/leaderboard";

constexpr int PORT = 3000;

// per-socket information, if we need it
struct socket_data {
  user_t user;
};

// default "topic" that websockets can subscribe to
constexpr std::string DEFAULT_TOPIC = "default";

constexpr int IDLE_TIMEOUT = 10;
const std::string JSON_ENCODE_ERROR = R"({"error": "Error encoding JSON."})";

std::atomic<game_status_t> game_status = WAITING;
std::atomic<uWS::Loop*> api_loop = nullptr;

exchange_t exchange;

void send_response(uWS::HttpResponse<true>* res, const auto& response) {
  res->end(glz::write_json(response).value_or(JSON_ENCODE_ERROR));
}

std::string get_email(uWS::HttpRequest *req) {
  return std::string(req->getHeader("x-email"));
}

me_response_t make_me_response(const std::string &email) {
  me_response_t response;
  response.is_admin = auth::is_admin(email);

  if (email.empty()) {
    response.error = "Not logged in";
    return response;
  }
  response.id = auth::find_user(email);
  if (response.id.has_value()) {
    response.username = auth::usernames[*response.id];
  }
  return response;
}

void get_me(uWS::HttpResponse<true> *res, uWS::HttpRequest *req) {
  send_response(res, make_me_response(get_email(req)));
}

void get_state(uWS::HttpResponse<true> *res, uWS::HttpRequest *req) {
  auto user = auth::find_user(get_email(req));
  if (!user.has_value()) {
    state_response_t response;
    response.error = "Not registered.";
    send_response(res, response);
    return;
  }
  send_response(res, exchange.get_state(*user));
}

void get_leaderboard(uWS::HttpResponse<true>* res,
                     uWS::HttpRequest* /* req */) {
  send_response(res, exchange.get_leaderboard());
}

void handle_register(uWS::HttpResponse<true>* res, uWS::HttpRequest* req) {
  auto email = get_email(req);
  auto username = std::string(req->getQuery("username"));
  auto error = auth::handle_register(email, username, exchange);
  if (error.has_value()) {
    me_response_t response;
    response.error = error;
    send_response(res, response);
    return;
  }
  logging::log_user(email, username);
  send_response(res, make_me_response(email));
}

outgoing_message_t handle_message(user_t user, std::string_view message) {
  incoming_message_t incoming;
  auto ec = glz::read_json(incoming, message);
  outgoing_message_t response;
  if (ec) {
    response.error = std::string(ec.custom_error_message);
    return response;
  }
  switch (incoming.type) {
    case ORDER:
      if (!incoming.order.has_value()) {
        response.error = "Must provide order field";
        break;
      }
      incoming.order->user = user;
      response.order_result = exchange.place_order(incoming.order.value());
      response.type = message_t::ORDER;
      if (response.order_result->error.has_value()) {
        response.error = response.order_result->error;
      }
      break;
    case CANCEL:
      if (!incoming.cancel.has_value()) {
        response.error = "Must provide cancel field";
        break;
      }
      response.cancelled =
          exchange.cancel_order(user, incoming.cancel->asset, incoming.cancel->side,
                                incoming.cancel->order_id);
      response.type = message_t::CANCEL;
      if (!response.cancelled.has_value()) {
        response.error = "Order not found";
      }
      break;
  }
  return response;
}

void get_status(uWS::HttpResponse<true>* res, uWS::HttpRequest*) {
  send_response(res, status_response_t{.status = game_status.load()});
}

void run_api() {
  api_loop = uWS::Loop::get();
  uWS::SSLApp app = uWS::SSLApp();
  app.get("/api/status", get_status);
  app.get(STATE_URL, get_state);
  app.get(LEADERBOARD_URL, get_leaderboard);
  app.post(REGISTER_URL, handle_register);
  app.get(ME_URL, get_me);
  app.ws<socket_data>(
      "/ws",
      {
          .idleTimeout = IDLE_TIMEOUT,
          .upgrade =
              [](uWS::HttpResponse<true>*res, uWS::HttpRequest *req,
                us_socket_context_t *context) {
                  auto user = auth::find_user(get_email(req));
                  if (!user.has_value()) {
                    res->writeStatus("401 Unauthroized")->end();
                    return;
                  }
                  res->upgrade<socket_data>(
                    {.user = *user}, req->getHeader("sec-websocket-key"),
                    req->getHeader("sec-websocket-protocol"),
                    req->getHeader("sec-websocket-extensions"),
                    context
                  );
                },
          .open =
              [](uWS::WebSocket<true, true, socket_data>* ws) {
                ws->subscribe(DEFAULT_TOPIC);
              },
          .message =
              [&app](uWS::WebSocket<true, true, socket_data>* ws,
                     std::string_view message, uWS::OpCode op_code) {
                if (game_status != LIVE) {
                  outgoing_message_t out;
                  out.error = game_status == WAITING ? "Game hasn't started." : "Game is over.";
                  ws->send(glz::write_json(out).value_or(JSON_ENCODE_ERROR), op_code);
                  return;
                }
                if (message.find('\n') != std::string_view::npos) {
                  return;
                }
                user_t user = ws->getUserData()->user;
                logging::log_message(user, message);
                outgoing_message_t outgoing = handle_message(user, message);
                if (outgoing.error.has_value()) {
                  ws->send(
                      glz::write_json(outgoing).value_or(JSON_ENCODE_ERROR),
                      op_code);
                } else {
                  app.publish(
                      DEFAULT_TOPIC,
                      glz::write_json(outgoing).value_or(JSON_ENCODE_ERROR),
                      op_code);
                }
              },
      });
  app.listen("127.0.0.1", PORT, [](us_listen_socket_t* listen_socket) {
    if (!listen_socket) {
      std::cerr << "Failed to listen on port " << PORT << "\n";
    }
  });
  app.run();
}

int main() {
  int game_number{};
  std::cout << "Enter game number: ";
  std::cin >> game_number;
  logging::init(game_number);

  // replay users
  std::ifstream users(logging::users_filename);
  if (users.is_open()) {
    std::string email;
    std::string username;
    while (users >> email >> username) {
      std::ignore = auth::handle_register(email, username, exchange);
    }
  }

  // replay messages
  std::ifstream messages(logging::messages_filename);
  if (messages.is_open()) {
    std::string message;
    while (getline(messages, message)) {
      auto space = message.find(' ');
      if (space == std::string::npos) {
        continue;
      }
      auto user = static_cast<user_t>(std::stoi(message.substr(0, space)));
      std::ignore = handle_message(user, message.substr(space + 1));
    }
  }

  std::thread api_thread(run_api);

  std::string input;
  std::cout << "Type \"start\" to start the game: ";
  while (std::cin >> input && input != "start") {
    std::cout << "Type \"start\" to start the game: ";
  }
  game_status = LIVE;

  std::cout << "Type \"end\" to end the game: ";
  while (std::cin >> input && input != "end") {
    std::cout << "Type \"end\" to end the game: ";
  }
  api_loop.load()->defer([] () {
    game_status = ENDED;
    logging::log_leaderboard(exchange.get_leaderboard());
    std::cout << "\nFinal leaderboard saved.\n";
  });

  std::cout << "Type \"quit\" to shut down: ";

  while (std::cin >> input && input != "quit") {
    std::cout << "Type \"quit\" to shut down : ";
  }

  std::_Exit(0);
}
