/*
 * script.js - Simple JavaScript for the HTTP server demo pages
 */

(function () {
    "use strict";

    /* Log page load time */
    window.addEventListener("load", function () {
        var loadTime = performance.now().toFixed(2);
        console.log("Page loaded in " + loadTime + " ms");

        /* Add a small footer note showing load time */
        var footer = document.querySelector("footer p");
        if (footer) {
            footer.textContent += " | Page loaded in " + loadTime + " ms";
        }
    });

    /* Highlight the current page in the nav */
    var currentPath = window.location.pathname;
    var links = document.querySelectorAll("nav a");
    for (var i = 0; i < links.length; i++) {
        if (links[i].getAttribute("href") === currentPath) {
            links[i].style.fontWeight = "bold";
            links[i].style.textDecoration = "underline";
        }
    }
})();
