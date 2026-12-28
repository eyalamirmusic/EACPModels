// node SinglePage.mjs <page.html> <app.js> <output.html> [<still.jpg>]
//
// Writes the page eacp made for a web app (<app>.html, which loads <app>.js)
// with the script inside it, so the one file runs from any static host or
// from file://. The app must be linked -sSINGLE_FILE=1 (EACP_WEB_SINGLE_FILE),
// so its wasm is already inside the script.
//
// The body starts with a loading screen (LoadingScreen.html beside this file,
// over the still when there is one), so the browser shows it before the rest
// of the page has arrived. The script follows it as base64, in chunks the
// browser never runs, each followed by a call that decodes it and moves the
// screen's bar. The page's loader is pointed at a blob: URL made from them.
// Emscripten embeds the wasm as raw UTF-8 text, whose NUL bytes, carriage
// returns and any "</script" would not survive the HTML parser if inlined as
// it is.

import {readFileSync, writeFileSync} from 'node:fs';
import {dirname, join} from 'node:path';

const [pagePath, scriptPath, outputPath, stillPath] = process.argv.slice(2);

if (!outputPath)
{
    console.error('usage: node SinglePage.mjs <page.html> <app.js> <output.html> '
                  + '[<still.jpg>]');
    process.exit(2);
}

// eacp's page code is either inline in the page (older eacp) or in
// eacp-app.js beside it (CMake/Web/Host/app.js), which goes inline too.
const hostScriptTag = '<script src="eacp-app.js"></script>';

function withHostScriptInline(html)
{
    if (!html.includes(hostScriptTag))
        return html;

    const hostScript = readFileSync(join(dirname(pagePath), 'eacp-app.js'), 'utf8');

    if (hostScript.toLowerCase().includes('</script'))
    {
        console.error('eacp-app.js contains "</script", so it cannot go inline');
        process.exit(1);
    }

    return html.replace(hostScriptTag, () => `<script>\n${hostScript}</script>`);
}

const page = withHostScriptInline(readFileSync(pagePath, 'utf8'));

function onlyMatch(pattern, what)
{
    const matches = [...page.matchAll(pattern)];

    if (matches.length === 1)
        return matches[0];

    console.error(`${pagePath}: expected ${what} once, found it ${matches.length} `
                  + 'times; eacp\'s host page (CMake/Web/Host/app.html) has changed, so '
                  + 'CMake/WebPages/SinglePage.mjs needs updating to match.');
    process.exit(1);
}

const [loader] = onlyMatch(/element\.src = config\.script;/g, 'the script\'s loader');
const [bodyTag] = onlyMatch(/<body>/g, '<body>');
const [, title] = onlyMatch(/<title>([^<]*)<\/title>/g, '<title>');

// A multiple of 3, so that no chunk but the last ends in base64 padding.
const chunkSize = 3 * 64 * 1024;

function chunksOf(bytes)
{
    const chunks = [];

    for (let start = 0; start < bytes.length; start += chunkSize)
        chunks.push(bytes.subarray(start, start + chunkSize).toString('base64'));

    return chunks;
}

function stillImage()
{
    if (!stillPath)
        return '';

    const data = readFileSync(stillPath).toString('base64');
    return `<img id="loading-still" alt="" src="data:image/jpeg;base64,${data}">`;
}

const chunks = chunksOf(readFileSync(scriptPath));

const loadingScreen
    = readFileSync(join(import.meta.dirname, 'LoadingScreen.html'), 'utf8')
          .replaceAll('@TITLE@', () => title)
          .replace('@CHUNK_COUNT@', () => chunks.length)
          .replace('@STILL@', stillImage);

const embedded = chunks.map(
    chunk => `<script type="application/octet-stream">${chunk}</script>`
             + '<script>appLoadingScreen.received()</script>\n');

const output = page.replace(loader, () => 'element.src = appLoadingScreen.scriptUrl();')
                   .replace(bodyTag, () => bodyTag + '\n' + loadingScreen + embedded.join(''));

writeFileSync(outputPath, output);
