// runs once per user: our wallpaper instead of the stock one
for (const d of desktops()) { d.wallpaperPlugin = "org.kde.image"; d.currentConfigGroup = ["Wallpaper", "org.kde.image", "General"]; d.writeConfig("Image", "file:///usr/share/wallpapers/Freedom"); }
