import * as ReactDOM from "react-dom/client";
import React from "react";
import Game from "./Game";
import BigBoard from "./BigBoard"

const root = ReactDOM.createRoot(document.getElementById("root")!);
root.render(
  <React.StrictMode>
    {window.location.search === "?board" ? <BigBoard /> : <Game />}
  </React.StrictMode>,
);
