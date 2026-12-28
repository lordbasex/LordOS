-- lordos-mac-audio12: the first volume of a 12-inch MacBook's speakers (docs/MAC-DRIVERS.md).
--
-- A new output starts at LordOS's 80 %. These speakers have no volume of their own and no protection but ours, so
-- theirs starts 20 dB under the driver's cap (0.1; the slider, which is cubic, shows 46 %). Only the first time: a
-- volume the person has chosen is stored and comes back. Any other card, and the headphones, are left alone.
--
-- SPDX-License-Identifier: GPL-2.0-or-later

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
    local p = event:get_subject ().properties
    local mark = (p ["api.alsa.card.components"] or "") .. " " .. (p ["alsa.components"] or "")
    local selected = event:get_data ("selected-routes")

    if not selected or not mark:find ("LordOS-MacBook12", 1, true) then
      return
    end
    for id, json in pairs (selected) do
      local route = Json.Raw (json):parse ()

      if route.name == "lordos-macbook12-speaker" and not (route.props and route.props.channelVolumes) then
        route.props = route.props or {}
        route.props.channelVolumes = Json.Array { START }
        route.props = Json.Object (route.props)
        selected [id] = Json.Object (route):to_string ()
      end
    end
    event:set_data ("selected-routes", selected)
  end
}:register ()
