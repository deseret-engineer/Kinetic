-- Kinetic: the app's window.
-- Put into Omarchy's Hyprland toggles by `kinetic setup`; removing Kinetic takes it out.

-- The Kinetic app (a window of the Omarchy shell): floating, centered.
hl.window_rule({ match = { class = "^org.quickshell$", title = "^Kinetic$" }, float = true, center = true, size = { 1060, 740 } })

