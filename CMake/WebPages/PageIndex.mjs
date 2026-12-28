// node PageIndex.mjs <apps.json> <gallery.json> <stills directory> <pages directory>
//
// Writes index.html, the gallery of the demo pages (<app>.html) already in
// the pages directory, from PageIndex.html beside this file, and copies the
// demos' stills to stills/ beside it.
//
// apps.json, which WebPages.cmake writes, has the site's title and URL and
// each app's name and description. gallery.json has the order, the groups and
// the cards' text. An app it leaves out joins the last group, under its own
// description, and one without a still gets a drawn placeholder.

import {copyFileSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync}
    from 'node:fs';
import {join} from 'node:path';
import {gzipSync} from 'node:zlib';

const [appsPath, galleryPath, stillsPath, pagesPath] = process.argv.slice(2);

if (!pagesPath)
{
    console.error('usage: node PageIndex.mjs <apps.json> <gallery.json> '
                  + '<stills directory> <pages directory>');
    process.exit(2);
}

const readJson = path => JSON.parse(readFileSync(path, 'utf8'));
const site = readJson(appsPath);
const gallery = readJson(galleryPath);
const siteUrl = site.url.replace(/\/*$/, '/');
const apps = new Map(site.apps.map(app => [app.app, app]));

const escapes = {'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;'};
const escapeHtml = text => text.replace(/[&<>"]/g, character => escapes[character]);

const stillOf = app => `stills/${app}.jpg`;
const hasStill = app => existsSync(join(stillsPath, `${app}.jpg`));

function copyStills()
{
    const output = join(pagesPath, 'stills');
    rmSync(output, {recursive: true, force: true});
    mkdirSync(output, {recursive: true});

    for (const app of [...apps.keys()].filter(hasStill))
        copyFileSync(join(stillsPath, `${app}.jpg`), join(pagesPath, stillOf(app)));
}

// GitHub Pages sends the pages gzipped, about half their size on disk, so
// that is what a visitor downloads.
function downloadSize(app)
{
    const bytes = gzipSync(readFileSync(join(pagesPath, `${app}.html`))).length;
    return `${Math.max(1, Math.round(bytes / 1e6))} MB`;
}

const placeholder = `<svg class="still" viewBox="0 0 320 180" preserveAspectRatio="xMidYMid slice" aria-hidden="true">
<g fill="none" stroke="currentColor" stroke-width="1.5" stroke-linejoin="round"><path d="M160 46l38 22v44l-38 22-38-22V68z"/><path d="M122 68l38 22 38-22M160 90v44"/></g></svg>`;

function still(card, isHero)
{
    if (!hasStill(card.app))
        return placeholder;

    const loading = isHero ? 'fetchpriority="high"' : 'loading="lazy" decoding="async"';
    return `<img class="still" src="${stillOf(card.app)}" width="1280" height="720" `
           + `alt="${escapeHtml(card.alt ?? '')}" ${loading}>`;
}

function cardHtml(card, heading, isHero = false)
{
    const {app} = card;
    const name = escapeHtml(apps.get(app).name);
    const text = escapeHtml(card.text ?? apps.get(app).description);

    return `<a class="${isHero ? 'card hero' : 'card'}" href="${app}.html" aria-labelledby="${app}-name" aria-describedby="${app}-text ${app}-size">
<div class="frame">${still(card, isHero)}<span class="cue" aria-hidden="true"><svg viewBox="0 0 10 12"><path d="M0 0l10 6-10 6z"/></svg><span>Launch</span></span></div>
<div class="caption"><${heading} id="${app}-name">${name}</${heading}><p id="${app}-text">${text}</p><span class="size" id="${app}-size">${downloadSize(app)}</span></div>
</a>`;
}

function groupHtml(group)
{
    const note = group.text ? `<p>${escapeHtml(group.text)}</p>` : '';
    const items = group.cards.map(card => `<li>${cardHtml(card, 'h3')}</li>`).join('\n');

    return `<section class="${group.style}">
<div class="group"><h2>${escapeHtml(group.title)}</h2>${note}</div>
<ul>
${items}
</ul>
</section>`;
}

function publishedGroups(hero)
{
    const isPublished = card => apps.has(card.app);
    const groups = gallery.groups.map(
        group => ({...group, cards: group.cards.filter(isPublished)}));

    const listed = new Set(groups.flatMap(group => group.cards).map(card => card.app));
    const unlisted = [...apps.keys()].filter(app => app !== hero?.app && !listed.has(app));
    groups.at(-1).cards.push(...unlisted.map(app => ({app})));

    return groups.filter(group => group.cards.length > 0);
}

function shareImage(hero)
{
    if (!hero || !hasStill(hero.app))
        return '<meta name="twitter:card" content="summary">';

    const url = escapeHtml(siteUrl + stillOf(hero.app));
    const alt = escapeHtml(hero.alt ?? '');

    return `<meta property="og:image" content="${url}">
<meta property="og:image:width" content="1280">
<meta property="og:image:height" content="720">
<meta property="og:image:alt" content="${alt}">
<meta name="twitter:card" content="summary_large_image">`;
}

const hero = apps.has(gallery.hero?.app) ? gallery.hero : undefined;

const values = {
    TITLE: escapeHtml(site.title),
    SUMMARY: escapeHtml(gallery.summary),
    REPOSITORY: escapeHtml(gallery.repository),
    URL: escapeHtml(siteUrl),
    SHARE_IMAGE: shareImage(hero),
    HERO: hero ? cardHtml(hero, 'h2', true) : '',
    GROUPS: publishedGroups(hero).map(groupHtml).join('\n'),
};

copyStills();

const template = readFileSync(join(import.meta.dirname, 'PageIndex.html'), 'utf8');
writeFileSync(join(pagesPath, 'index.html'),
              template.replace(/@([A-Z_]+)@/g, (_, name) => values[name]));
