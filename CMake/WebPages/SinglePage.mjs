// node SinglePage.mjs <page.html> <app.js> <output.html>
//
// Writes the page eacp made for a web app (<app>.html, which loads <app>.js)
// with the script inside it, so the one file runs from any static host or
// from file://. The app must be linked -sSINGLE_FILE=1 (EACP_WEB_SINGLE_FILE),
// so its wasm is already inside the script.
//
// The script goes in as base64 in a script element the browser never runs,
// and the page's loader is pointed at a blob: URL made from it. Emscripten
// embeds the wasm as raw UTF-8 text, whose NUL bytes, carriage returns and
// any "</script" would not survive the HTML parser if inlined as it is.

import {readFileSync, writeFileSync} from 'node:fs';
import {dirname, join} from 'node:path';

const [pagePath, scriptPath, outputPath] = process.argv.slice(2);

if (!outputPath)
{
    console.error('usage: node SinglePage.mjs <page.html> <app.js> <output.html>');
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

const loader = 'element.src = config.script;';
const page = withHostScriptInline(readFileSync(pagePath, 'utf8'));
const loaderCount = page.split(loader).length - 1;

if (loaderCount !== 1)
{
    console.error(`${pagePath}: expected "${loader}" once, found it ${loaderCount} `
                  + 'times; eacp\'s host page (CMake/Web/Host/app.html) has changed, so '
                  + 'CMake/WebPages/SinglePage.mjs needs updating to match.');
    process.exit(1);
}

if (!page.includes('</head>'))
{
    console.error(`${pagePath}: no </head> to put the script before`);
    process.exit(1);
}

const encoded = readFileSync(scriptPath).toString('base64');

const embedded = `<script id="embedded-app-script" type="application/octet-stream">${encoded}</script>
<script>
// The app's script, decoded from the element above into a blob: URL the
// page's loader loads in place of a file of its own.
function embeddedAppScriptUrl()
{
    const text = document.getElementById('embedded-app-script').textContent;
    const bytes = typeof Uint8Array.fromBase64 === 'function'
                      ? Uint8Array.fromBase64(text)
                      : Uint8Array.from(atob(text), c => c.charCodeAt(0));
    const type = 'text/javascript;charset=utf-8';
    return URL.createObjectURL(new Blob([bytes], {type}));
}
</script>
</head>`;

const output = page.replace('</head>', () => embedded)
                   .replace(loader, () => 'element.src = embeddedAppScriptUrl();');

writeFileSync(outputPath, output);
