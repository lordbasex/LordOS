-- lordos-mac-audio12: the first volume of a 12-inch MacBook's speakers (docs/MAC-DRIVERS.md).
--
-- A new output starts at LordOS's 80 %. These speakers have no volume of their own and no protection but ours, so
-- theirs starts 20 dB under the driver's cap (0.1; the slider, which is cubic, shows 46 %). Only the first time: a
-- volume the person has chosen is stored and comes back. Any other output is left alone: the name is that of a route
-- that only this package's profile has (lordos-macbook12-speaker.conf).
--
-- SPDX-License-Identifier: GPL-2.0-or-later

devinfo = require ("device-info-cache")

local START = 0.1

SimpleEventHook {
  name = "lordos/mac-audio12-first-volume",
  after = { "device/find-stored-routes", "device/find-best-routes", "device/apply-route-props" },
  before = "device/apply-routes",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "select-routes" },
    },
  },
  execute = function (event)
    local info = devinfo:get_device_info (event:get_subject ())
    local selected = event:get_data ("selected-routes")

    if not info or not selected then
      return
    end
    local changed = {}
    for id, json in pairs (selected) do
      local route = Json.Raw (json):parse ()
      local ri = devinfo.find_route_info (info, route, false)

      if ri and ri.name == "lordos-macbook12-speaker" and not (route.props and route.props.channelVolumes) then
        json = Json.Object {
          index = ri.index,
          props = Json.Object {
            mute = route.props and route.props.mute or false,
            channelVolumes = Json.Array { START },
          },
        }:to_string ()
      end
      changed [id] = json
    end
    event:set_data ("selected-routes", changed)
  end
}:register ()
