.pragma library

var files = ["dawn-ridge.jpg","blue-hour.jpg","tidal-light.jpg","desert-dusk.jpg"]

var translations = {
    "en": {
        "title": "Side backgrounds",
        "black": "Black",
        "builtin": "Built-in",
        "custom": "Custom",
        "slideshow": "Slideshow",
        "interval": "Both sides change to random portraits every 20 seconds.",
        "preview": "Side previews",
        "select": "Select a preview to choose the image for that side.",
        "left": "Left",
        "right": "Right",
        "brightness": "Background brightness",
        "images": "Images"
    }
}

function words(locale) {
    // English-only edition. locale is unused.
    return translations.en
}
