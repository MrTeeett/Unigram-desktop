# Unigram branding and identity

The organization is Unigram LLC. Product modules use Unigram/unigram names:
Java packages org.unigram, C++ namespaces Unigram/unigram, native targets,
JNI entry points, build scripts, resources and feature metadata.

The executable is Unigram.exe on Windows, with Unigram bundle/package identity
and publisher metadata. Installer, updater, autostart, shortcuts and notification
activation share the new application identity; installer cleanup stays inside
its selected application directory and does not remove Telegram profiles. New
default profiles use UnigramDesktop. Earlier unpublished protected profiles are
kept separate and require a fresh profile; see device-profile.md. Explicit
portable-profile folders remain supported.

Vector masters live in .fork/branding/. settings.svg is the unfilled outline
used by the settings button, without a colored tile. The tray has outline/filled
masks. Their tight square canvas removes the original artwork's oversized margins
so the glyph fills the system tray slot at small sizes. The macOS templates use
the same canvas. The ghost mask is tinted from the current light, dark or custom theme.

Device-profile protection and OS credential namespaces use Unigram. Serialized
preference keys, server protocols and the .nxsettings exchange format retain their
existing bytes to synchronize with existing servers. External repositories
and pinned generator names retain their original names. These are compatibility
identifiers, not active modules. Agent guidance stays local and ignored.

The about/version block separates the product from its Telegram base: Unigram
Desktop, Unigram version dev, then the upstream Telegram version. No Unigram release
number exists yet. Installer/package versions and Telegram update checks retain
the upstream numeric version.
