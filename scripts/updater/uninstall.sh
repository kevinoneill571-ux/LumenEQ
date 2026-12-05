#!/bin/bash
# Removes Lumen EQ and its auto-updater for the current user.
launchctl bootout "gui/$(id -u)/com.lumenaudio.lumeneq.updater" >/dev/null 2>&1
rm -f  "$HOME/Library/LaunchAgents/com.lumenaudio.lumeneq.updater.plist"
rm -rf "$HOME/Library/Audio/Plug-Ins/Components/Lumen EQ.component" \
       "$HOME/Library/Audio/Plug-Ins/VST3/Lumen EQ.vst3" \
       "$HOME/Library/Application Support/Lumen EQ"
pkgutil --forget com.lumenaudio.lumeneq.plugins >/dev/null 2>&1
killall -9 AudioComponentRegistrar >/dev/null 2>&1
echo "Lumen EQ removed."
