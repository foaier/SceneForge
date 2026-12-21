import QtQuick

Palette {
    window: Theme.panel
    windowText: Theme.text
    base: Theme.field
    alternateBase: Theme.raised
    text: Theme.text
    placeholderText: Theme.muted
    button: Theme.raised
    buttonText: Theme.text
    brightText: Theme.accent
    highlight: Theme.accent
    highlightedText: Theme.ink
    light: Theme.hover
    mid: Theme.outline
    midlight: Theme.border
    dark: Theme.canvas
    shadow: "#080B10"
    link: "#9FC8FF"
    disabled.windowText: Theme.disabled
    disabled.text: Theme.disabled
    disabled.buttonText: Theme.disabled
    disabled.brightText: Theme.disabled
}
