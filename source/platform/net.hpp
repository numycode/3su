#pragma once

// The console's socket service (soc), shared by the relay link and HTTP.

#include <string>

namespace platform {

// Starts soc once. False (with a reason) when it cannot.
bool startSockets(std::string* error);
// True when the console has an internet connection (an IP address).
bool hasInternet();
void stopSockets(); // at exit
// The app's User-Agent for web requests: "3su/<version> (+repository URL)".
const char* userAgent();

} // namespace platform
