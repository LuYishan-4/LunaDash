#pragma once

#include "core/geometry/Geometry.hpp"

#include <cstddef>
#include <string>

namespace LunaDash {

struct ClientWindow;

bool clientReady(const ClientWindow *client);
bool clientIsTransientOf(const ClientWindow *client,
                         const ClientWindow *ancestor, std::size_t maxDepth);
// A dialog of a shown layer surface (a portal dialog a shell panel opened):
// it goes above that layer and has the keyboard.
bool clientIsLayerDialog(const ClientWindow *client);
// Windows that are not tiled but float at their own size: dialogs and other
// windows with a parent, X11 dialogs, menus, splash screens and the like, and
// windows of a fixed size (their minimum and maximum sizes are the same).
bool clientWantsFloating(const ClientWindow &client);
// A splash screen (X11): centred on the screen, whatever its position.
bool clientIsSplash(const ClientWindow &client);
void setClientActivated(ClientWindow *client, bool active);
void closeClient(ClientWindow *client);
void setClientMinimizedHint(ClientWindow *client, bool minimized);
void setClientMaximizedHint(ClientWindow *client, bool maximized);
void setClientFullscreenHint(ClientWindow *client, bool fullscreen);
// Tells an xdg window it is being resized by the pointer.
void setClientResizing(ClientWindow *client, bool resizing);

void configureClientSurface(ClientWindow *client, const Rect &rectangle);

void applyClientContentScale(ClientWindow &client);

Size clientCommittedSize(const ClientWindow &client);
// What of it shows: a tile larger than its place (its minimum size, say) is cut
// to the place rather than drawn over its neighbours; while it resizes, to the
// animated size.
Size clientShownSize(const ClientWindow &client);
// Places the window's surfaces so its geometry starts at its tree, scaled
// by its content scale.
void placeClientContent(ClientWindow &client);
// The window inside its surface, in surface coordinates: an xdg window
// geometry, or all of an X11 surface.
Rect clientWindowGeometry(const ClientWindow &client);
// The smallest size the client accepts (0 where it sets none).
Size clientMinimumSize(const ClientWindow &client);

bool readClientProtocolMetadata(ClientWindow *client);

bool isUtilityWindow(const std::string &appId);

} // namespace LunaDash
