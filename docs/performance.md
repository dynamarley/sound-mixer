# Performance measurement

1. Build `Release` for x64 and launch the packaged app with no mixer window open.
2. In Task Manager, add CPU, working set and thread count columns. Record a five minute idle average; the target is below 0.1% CPU and 80 MB working set.
3. Start and stop Discord, Spotify, Chrome and Edge audio sessions. Confirm that only the affected card changes and that no UI refresh occurs more often than 100 ms.
4. Switch the default output device, close an audio application, and sleep/wake the machine. Confirm one coalesced update per event.
5. Use Windows Performance Recorder with the CPU Usage and Audio graphs for a 60 second trace. Check that the Rust worker blocks between notifications and that the UI thread has no sustained redraw.

If a machine has a driver that emits duplicate notifications, retain the 100 ms debounce window and coalesce by session id.
