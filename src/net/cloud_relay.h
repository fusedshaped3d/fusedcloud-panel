#pragma once
#include <string>

enum class RelayStatus { Off, NoWifi, Connecting, Online, AuthFailed };

void cloudRelayBegin();
void cloudRelayLoop();
void cloudRelayReconnect();
RelayStatus cloudRelayStatus();
std::string cloudRelayStatusText();
