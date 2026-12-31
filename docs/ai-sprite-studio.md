# AI Sprite Studio

Objects mode can ask [AI Sprite Studio](https://aispritestudio.com/docs/) for a
new sprite for the selected object. Open it with **Object tools → Generate
sprite with AI…**, **Generate sprite with AI…** in the object context menu, or
**Generate Sprite with AI...** in the map context menu. The map entry opens
the item under the cursor in Objects mode, or in Split if it is on, and clears the object search if it
hid that item. Nothing is sent until you press **Generate**.

![AI Sprite Studio dialog in Objects mode](screenshots/ai-sprite-studio.png)

## Workflow

1. The account line shows whether a key is set and the remaining credits
   (`GET /credits`, free). Paste your **AI Sprite Studio API Key** (and optional
   **Gemini API Key**) under **Account…**. On Windows they are stored in Windows
   Credential Manager; elsewhere in the application settings.
   `AISPRITESTUDIO_API_KEY` and `GEMINI_API_KEY` take precedence when set.
2. The model is suggested from the object: ground → Grounds sheet (256×256),
   wall → Walls sheet (128×128), larger than 1×1 → Oblique object (64×64),
   otherwise Flat 2D item (32×32). The cost is shown before generating.
3. **Visual Description** is filled from the item name (items.xml or items.otb),
   its flags (ground, wall, container, liquid container, hangable) and two or
   three colour words taken from the current sprite. **Refill** rebuilds it.
4. Each option is its own generation. Options appear as soon as they finish and
   can be compared with the current sprite on a checker, grass, dark or light
   background at 1×, 2× or 4×.
5. **Fit into the object** keeps the size, scales with nearest-neighbour or crops
   the centre. Grounds sheets default to a centre crop, because the sheet's
   centre is filled terrain. **Remove semi-transparent pixels** makes every pixel
   fully opaque or fully transparent.
6. **Replace sprite** imports the image into the frame and pattern shown in the
   preview. **Create as new object** duplicates the object first. Both stage a
   texture edit like dropping a PNG on the preview: press **Apply**, then
   **Compile client** to write the client files. Undo works as for any other
   texture edit.

## Design decisions

- **Text only.** The public API does not accept reference images, image-to-image
  input or style references. The current sprite is shown for comparison and is
  never uploaded; its colours are described in words instead.
- **One request per option.** The API returns one PNG per generation. Every
  request carries its own `Idempotency-Key`, so a retried submission is never
  charged twice.
- **Polling and limits.** Jobs are polled every 3 seconds and submissions are
  limited to 10 per minute, as the API documentation asks. A 429 response pauses
  the queue for `Retry-After` seconds. Queued jobs can be cancelled (refunded);
  running jobs cannot. A job cancelled between submission attempts has no ID yet,
  so it cannot be cancelled on the server. If an earlier attempt may have reached
  the server (a lost connection or a 5xx answer), the card says "May still be
  charged." instead of "Cancelled before sending."
- **Results are never lost.** Jobs keep running when the dialog closes. Every
  finished PNG and a JSON line per job (prompt, model, credits, job ID) are kept
  in the `ai-sprites` folder under the application data folder.
- **Results belong to one object.** Options generated for one object cannot be
  applied to another; opening the dialog for a different object starts a new
  request.
- **No new dependency.** The client uses `QNetworkAccessManager`, like the AI Map
  Assistant. The model list is built in because the REST API has no model list
  endpoint.

## Not yet supported

- Outfits (creature sheets) can be generated and saved as PNG, but not imported.
- Cutting Walls and Grounds sheets into wall pieces and ground brushes with
  borders.
- An entry point in the palette, and batch generation for a whole brush.

`AISPRITESTUDIO_API_URL` replaces the API base URL. It exists for tests against a
local server.
