// The remote-control WebSocket API is a way in to the machine score runs on:
// it sets device parameters, drives transport, and -- if allowed -- evaluates
// JavaScript. These pin the controls on who may do that.

#include <RemoteControl/Settings/Model.hpp>
#include <RemoteControl/Websockets/DocumentPlugin.hpp>

#include <score/application/ApplicationContext.hpp>

#include <QElapsedTimer>
#include <QtWebSockets/QWebSocket>

#include <score_test/App.hpp>
#include <score_test/Document.hpp>

#include <catch2/catch_all.hpp>

namespace
{
//! Run the event loop until `pred` holds or we give up.
template <typename Pred>
bool spin_until(Pred pred, int timeoutMs = 3000)
{
  QElapsedTimer t;
  t.start();
  while(!pred())
  {
    if(t.elapsed() > timeoutMs)
      return false;
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  return true;
}

RemoteControl::WS::ReceiverSettings testSettings(const QString& token)
{
  RemoteControl::WS::ReceiverSettings s;
  s.port = 0; // let the OS pick, so parallel test runs do not collide
  s.localOnly = true;
  s.token = token;
  s.allowScripting = false;
  return s;
}
}

TEST_CASE("The remote control server refuses a client with no token", "[remote]")
{
  score::test::run_in_app([](const score::GUIApplicationContext& ctx) {
    auto* doc = score::test::new_document(ctx);
    REQUIRE(doc);

    RemoteControl::WS::Receiver receiver{doc->context()};
    receiver.open(testSettings(QStringLiteral("the-right-token")));
    REQUIRE(receiver.isOpen());

    QWebSocket client;
    bool connected{};
    QObject::connect(&client, &QWebSocket::connected, [&] { connected = true; });

    client.open(QUrl{QStringLiteral("ws://127.0.0.1:%1/").arg(receiver.port())});

    // The socket may reach "connected" at the protocol level before the server
    // hangs up, so what matters is that it does not stay a client of ours.
    spin_until([&] { return !receiver.clients().empty(); }, 1000);
    CHECK(receiver.clients().empty());
  });
}

TEST_CASE("The remote control server refuses a client with the wrong token", "[remote]")
{
  score::test::run_in_app([](const score::GUIApplicationContext& ctx) {
    auto* doc = score::test::new_document(ctx);
    REQUIRE(doc);

    RemoteControl::WS::Receiver receiver{doc->context()};
    receiver.open(testSettings(QStringLiteral("the-right-token")));
    REQUIRE(receiver.isOpen());

    QWebSocket client;
    client.open(QUrl{QStringLiteral("ws://127.0.0.1:%1/?token=guess")
                         .arg(receiver.port())});

    spin_until([&] { return !receiver.clients().empty(); }, 1000);
    CHECK(receiver.clients().empty());
  });
}

TEST_CASE("The remote control server serves a client with the token", "[remote]")
{
  score::test::run_in_app([](const score::GUIApplicationContext& ctx) {
    auto* doc = score::test::new_document(ctx);
    REQUIRE(doc);

    RemoteControl::WS::Receiver receiver{doc->context()};
    receiver.open(testSettings(QStringLiteral("the-right-token")));
    REQUIRE(receiver.isOpen());

    QWebSocket client;
    QStringList received;
    QObject::connect(
        &client, &QWebSocket::textMessageReceived,
        [&](const QString& m) { received.push_back(m); });

    client.open(QUrl{QStringLiteral("ws://127.0.0.1:%1/?token=the-right-token")
                         .arg(receiver.port())});

    REQUIRE(spin_until([&] { return !receiver.clients().empty(); }));

    // On accepting a client the server sends it the device tree.
    REQUIRE(spin_until([&] { return !received.empty(); }));
    CHECK(received.front().contains("DeviceTree"));
  });
}

TEST_CASE("An empty token serves nobody", "[remote]")
{
  score::test::run_in_app([](const score::GUIApplicationContext& ctx) {
    auto* doc = score::test::new_document(ctx);
    REQUIRE(doc);

    // A blank token must not degrade to "no password required": the settings
    // generate one precisely so that this state is unreachable, and if it is
    // reached anyway the server has to stay shut rather than open wide.
    RemoteControl::WS::Receiver receiver{doc->context()};
    receiver.open(testSettings(QString{}));
    REQUIRE(receiver.isOpen());

    QWebSocket client;
    client.open(QUrl{QStringLiteral("ws://127.0.0.1:%1/").arg(receiver.port())});

    spin_until([&] { return !receiver.clients().empty(); }, 1000);
    CHECK(receiver.clients().empty());
  });
}

TEST_CASE("Scripting is off unless asked for", "[remote]")
{
  score::test::run_in_app([](const score::GUIApplicationContext& ctx) {
    // The Console message evaluates arbitrary JavaScript in this process. It
    // used to be served to anyone who could reach the port.
    auto& settings = ctx.settings<RemoteControl::Settings::Model>();
    CHECK_FALSE(settings.getAllowScripting());
    CHECK(settings.getLocalOnly());
    CHECK_FALSE(settings.getEnabled());
    CHECK_FALSE(settings.getToken().isEmpty());
  });
}
