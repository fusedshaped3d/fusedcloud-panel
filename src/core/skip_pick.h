// Skip objects (Bambu Handy style): Bambu 3MF files carry Metadata/pick_N.png,
// a top-down plate image where each object is filled with a flat colour that
// encodes its identify_id, and top_N.png, the matching top view. This finds
// every object in the pick image (pixel count, centre, box) so the UI can
// show numbered parts and map a tap to an object id. Portable, unit-tested.
#pragma once
#include <cstdint>
#include <map>
#include <vector>

struct PickObject {
  int id = 0;
  long pixels = 0;
  int cx = 0, cy = 0;          // centre (pick image pixels)
  int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
};

struct PickMap {
  int w = 0, h = 0;
  bool swapped = false;        // colour -> id byte order found in this image
  std::vector<PickObject> objects;
  // per-pixel object index into objects (-1 = none), for tap lookup and overlays
  std::vector<int16_t> index;
  int objectAt(int x, int y) const;   // id or 0
};

// rgba: 4 bytes per pixel. knownIds: identify_ids from slice_info (used to pick the
// colour byte order; empty = accept any non-black colour). Ignores tiny specks.
bool analysePick(const uint8_t* rgba, int w, int h, const std::vector<int>& knownIds, PickMap& out);
// Colour used for an id (r | g<<8 | b<<16), for tests and the demo files.
void pickColorFor(int id, uint8_t& r, uint8_t& g, uint8_t& b);
