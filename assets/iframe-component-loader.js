(function () {
  var script = document.currentScript;
  var component = script && script.getAttribute("data-component");

  if (!component) {
    throw new Error("Embedded component URL is missing");
  }

  fetch(component)
    .then(function (response) {
      if (!response.ok) {
        throw new Error("Component request failed with HTTP " + response.status);
      }
      return response.text();
    })
    .then(function (documentHtml) {
      document.open();
      document.write(documentHtml);
      document.close();
    })
    .catch(function (error) {
      console.error("Unable to load embedded component:", error);
      document.open();
      document.write(
        "<!doctype html><meta charset=\"utf-8\"><p>This component could not be loaded.</p>"
      );
      document.close();
    });
})();
