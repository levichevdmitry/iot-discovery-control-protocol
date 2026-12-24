# Two groups on one Wi-Fi network

1. Connect two ESP32 hubs and the devices to the same IPv4 subnet with client isolation disabled.
2. On Hub A, configure a default Deny policy and an Allow rule for `group = "room.alex"`.
3. On Hub B, configure a default Deny policy and an Allow rule for `group = "room.max"`.
4. Flash `ClassifiedDevice` on two boards, changing one board's group to `room.max` and giving each board a distinct ID or leaving IDs empty for factory MAC IDs.
5. Start both hubs, then both devices. Each hub responds only to a discover request it can definitively allow. Each device registers over TCP with the matching hub.

`GroupFilteredHub` shows the hub setup. The `accessKey` field is a public identifier and does not authenticate a device.
