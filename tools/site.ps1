# Makes the website (index.html, app/<id>.html, make.html, serenity.html) from apps.json.
# Pages are plain HTML first, so they read well in Horizon Browser (no CSS, no JavaScript there),
# and style.css + a little script dress them up in other browsers.
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$apps = Get-Content -Raw apps.json | ConvertFrom-Json
$repo = "https://github.com/NumberizeGaming/HorizonOS-AppStore"
$os = "https://numberizegaming.github.io/HorizonOS/"

function E($s) { [Net.WebUtility]::HtmlEncode([string]$s) }
function FileName($a) { ($a.name -replace '[^A-Za-z0-9]', '') + ".hzapp" }
function Size($a) { $f = "apps/$(FileName $a)"; if (Test-Path $f) { "{0} KB" -f [Math]::Ceiling((Get-Item $f).Length / 1024) } else { "" } }
function Write-Page($path, $html) { [IO.File]::WriteAllText((Join-Path $root $path), $html, (New-Object Text.UTF8Encoding($false))) }

function Page($title, $base, $body, $desc) {
@"
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>$(E $title)</title>
<meta name="description" content="$(E $desc)">
<link rel="icon" href="${base}icons/store.png">
<link rel="stylesheet" href="${base}style.css">
</head>
<body>
<header class="top">
<div class="wrap bar">
<a class="brand" href="${base}index.html"><img src="${base}icons/store.png" width="32" height="32" alt=""> <b>HorizonOS Application Store</b></a>
<nav class="links"> &nbsp; <a href="${base}index.html#apps">Apps</a> &nbsp;|&nbsp; <a href="${base}index.html#install">How to install</a> &nbsp;|&nbsp; <a href="${base}make.html">Make an app</a> &nbsp;|&nbsp; <a href="${base}serenity.html">Serenity Studio</a> &nbsp;|&nbsp; <a href="$os">HorizonOS</a></nav>
</div>
</header>
$body
<footer class="foot"><div class="wrap">
<hr>
<p>HorizonOS Application Store - apps for <a href="$os">HorizonOS</a> and ParadiseOS. Every app here is one <b>.hzapp</b> file that runs on both.
<br>Made something? <a href="${base}make.html">Put it in the store</a>.</p>
</div></footer>
</body>
</html>
"@
}

function Card($a, $base) {
    $f = FileName $a
@"
<tr class="card" data-cat="$(E $a.category)" data-text="$(E ($a.name + ' ' + $a.short + ' ' + $a.category).ToLower())">
<td class="ic"><a href="${base}app/$($a.id).html"><img src="${base}icons/$($a.id).png" width="64" height="64" alt="$(E $a.name) icon"></a></td>
<td class="txt"><h3><a href="${base}app/$($a.id).html">$(E $a.name)</a></h3>
<p class="cat">$(E $a.category)</p>
<p>$(E $a.short)</p></td>
<td class="dl"><a class="btn" href="${base}apps/$f" download>Download</a><br><small>$(Size $a)</small></td>
</tr>
"@
}

# ---------------------------------------------------------------- the home page
$cats = @($apps | ForEach-Object { $_.category } | Select-Object -Unique)
$chips = ($cats | ForEach-Object { "<button class=`"chip`" data-cat=`"$(E $_)`">$(E $_)</button>" }) -join "`n"
$cards = ($apps | ForEach-Object { Card $_ "" }) -join "`n"
$feat = $apps[0]
$body = @"
<section class="hero"><div class="wrap">
<h1>Apps for HorizonOS</h1>
<p class="lead">Games, tools and toys that install with one click. Every app is a single <b>.hzapp</b> file
that runs on HorizonOS and ParadiseOS.</p>
<table class="feature"><tr>
<td><a href="app/$($feat.id).html"><img src="icons/$($feat.id).png" width="96" height="96" alt="$(E $feat.name) icon"></a></td>
<td><p class="kicker">Featured</p><h2><a href="app/$($feat.id).html">$(E $feat.name)</a></h2><p>$(E $feat.short)</p>
<p><a class="btn big" href="apps/$(FileName $feat)" download>Download $(E $feat.name)</a></p></td>
</tr></table>
</div></section>

<main class="wrap">
<h2 id="apps">All apps</h2>
<div id="tools" class="tools" style="display:none">
<input id="q" type="search" placeholder="Search apps" aria-label="Search apps">
<button class="chip on" data-cat="">All</button>
$chips
</div>
<table class="grid" id="grid">
$cards
</table>
<p id="none" class="none" style="display:none">No apps match that search.</p>

<h2 id="install">How to install an app</h2>
<table class="steps"><tr>
<td><h3>1. Open this store in HorizonOS</h3><p>Click <b>App Store</b> in the Start menu, or open <b>Browser</b> and pick it on the home page.</p></td>
<td><h3>2. Click Download</h3><p>The app checks itself and installs into your <b>Apps</b> folder, which is <b>More Apps</b> in the Start menu.</p></td>
<td><h3>3. Open it</h3><p>Click <b>Open now</b> on the page that comes up, or double-click the app in Files whenever you like.</p></td>
</tr></table>
<p class="note">On an older HorizonOS without App Store in the Start menu, the browser puts the file in <b>Downloads</b>.
Double-click it there in Files to run it. You can also download apps on another computer and copy them over on a USB drive.</p>

<h2>Make your own</h2>
<p>Apps are written in C with the HorizonOS SDK: windows, drawing, mouse and keys, files and sound, in one small header.
<a href="make.html">Read how to make an app and add it to the store</a>.</p>
<p>Or make one the easy way, with no compiler at all: <a href="serenity.html">Serenity Studio</a>, built into HorizonOS 2.0 and also on Windows.</p>
</main>
<script>
(function () {
  var tools = document.getElementById('tools'), q = document.getElementById('q'), cat = '';
  var cards = [].slice.call(document.querySelectorAll('#grid .card')), none = document.getElementById('none');
  tools.style.display = '';
  function show() {
    var t = q.value.toLowerCase().trim(), n = 0;
    cards.forEach(function (c) {
      var ok = (!cat || c.getAttribute('data-cat') === cat) && (!t || c.getAttribute('data-text').indexOf(t) >= 0);
      c.style.display = ok ? '' : 'none'; if (ok) n++;
    });
    none.style.display = n ? 'none' : '';
  }
  [].forEach.call(tools.querySelectorAll('.chip'), function (b) {
    b.addEventListener('click', function () {
      cat = b.getAttribute('data-cat');
      [].forEach.call(tools.querySelectorAll('.chip'), function (x) { x.classList.toggle('on', x === b); });
      show();
    });
  });
  q.addEventListener('input', show);
})();
</script>
"@
Write-Page "index.html" (Page "HorizonOS Application Store" "" $body "Download games and apps for HorizonOS and ParadiseOS.")

# ---------------------------------------------------------------- a page for each app
New-Item -ItemType Directory -Force app | Out-Null
foreach ($a in $apps) {
    $f = FileName $a
    $shot = if (Test-Path "shots/$($a.id).png") { "<p class=`"shot`"><img src=`"../shots/$($a.id).png`" alt=`"$(E $a.name) running on HorizonOS`"></p>" } else { "" }
    $others = ($apps | Where-Object { $_.id -ne $a.id } | ForEach-Object { Card $_ "../" }) -join "`n"
    $body = @"
<main class="wrap">
<p class="crumbs"><a href="../index.html">Store</a> &rsaquo; <a href="../index.html#apps">$(E $a.category)</a> &rsaquo; $(E $a.name)</p>
<table class="apphead"><tr>
<td><img src="../icons/$($a.id).png" width="112" height="112" alt="$(E $a.name) icon"></td>
<td><h1>$(E $a.name)</h1><p class="by">by $(E $a.author) &middot; $(E $a.category) &middot; version $(E $a.version)</p>
<p>$(E $a.short)</p>
<p><a class="btn big" href="../apps/$f" download>Download</a> &nbsp; <small>$f &middot; $(Size $a)</small></p></td>
</tr></table>
$shot
<h2>About</h2>
<p>$(E $a.about)</p>
<h2>How to use it</h2>
<p>$(E $a.how)</p>
<h2>Details</h2>
<table class="info">
<tr><th>Works on</th><td>HorizonOS 1.4 and later, ParadiseOS 1.1 and later</td></tr>
<tr><th>Version</th><td>$(E $a.version)</td></tr>
<tr><th>Made by</th><td>$(E $a.author)</td></tr>
<tr><th>File</th><td>$f ($(Size $a))</td></tr>
<tr><th>Source code</th><td><a href="$repo/blob/main/src/$($a.id).c">src/$($a.id).c</a></td></tr>
</table>
<h2>More apps</h2>
<table class="grid">
$others
</table>
</main>
"@
    Write-Page "app/$($a.id).html" (Page "$($a.name) - HorizonOS Application Store" "../" $body $a.short)
}

# ---------------------------------------------------------------- making an app
$body = @"
<main class="wrap prose">
<h1>Make an app for HorizonOS</h1>
<p><b>New to making apps?</b> Try <a href="serenity.html">Serenity Studio</a> first: a simpler language, no setup, and Run shows your app at once.</p>
<p>A HorizonOS app is a small C program built with the SDK in this store's <a href="$repo/tree/main/sdk">sdk folder</a>.
It gets a window and a table of functions from the system (drawing, mouse and keys, files, sound, pictures)
and nothing else, so an app built today keeps working on later versions.</p>

<h2>1. Get the tools</h2>
<p>You need <a href="https://ziglang.org/download/">Zig</a> (it includes a C compiler and linker for every CPU) and a copy of this store's
<a href="$repo">repository</a>.</p>

<h2>2. Write it</h2>
<p>Start from <a href="$repo/blob/main/src/fireworks.c">src/fireworks.c</a>. Every app looks like this:</p>
<pre>#define HZAPP_APP
#include "../sdk/hzapp.h"

static void paint(hz_window *w) {
    int ww, hh; hz-&gt;window_size(w, &amp;ww, &amp;hh);
    hz-&gt;fill(w, 0, 0, ww, hh, HZ_RGB(20, 24, 40));
    hz-&gt;text(w, 20, 20, "Hello from my app!", HZ_RGB(255, 255, 255), 2);
}

HZ_MAIN {
    static const struct hz_handlers h = { paint, 0, 0, 0, 0 };
    return hz-&gt;window_open("My App", 400, 200, &amp;h, 0) ? 0 : 1;
}</pre>
<p>The full list of functions is in <a href="$repo/blob/main/sdk/hzapp.h">sdk/hzapp.h</a>. There is no C library: use the <code>hz</code> functions for memory, text formatting, time and files.</p>

<h2>3. Build it</h2>
<p>Add your app to <code>apps.json</code> (an id, a name, a category and a few lines about it), put the code in <code>src/&lt;id&gt;.c</code>
and a 32&times;32 icon in <code>icons/&lt;id&gt;.bmp</code> (and a 128&times;128 <code>.png</code> for the website), then run:</p>
<pre>powershell -File tools\build.ps1 -Zig C:\path\to\zig.exe</pre>
<p>That builds a 32-bit copy for HorizonOS and a 64-bit copy for ParadiseOS, packs both into <code>apps/YourApp.hzapp</code>
and remakes these web pages. Copy the .hzapp to HorizonOS on a USB drive to try it.</p>

<h2>4. Put it in the store</h2>
<p>Send a pull request to <a href="$repo">the store's repository</a> with your app's source, icon and apps.json entry.
Apps in the store are built from their source code, so everyone can see what an app does before they install it.
Please keep apps friendly, original and your own work.</p>
</main>
"@
Write-Page "make.html" (Page "Make an app - HorizonOS Application Store" "" $body "How to make an app for HorizonOS with the SDK.")
# ---------------------------------------------------------------- Serenity Studio
$studio = "https://github.com/NumberizeGaming/SerenityStudio"
$body = @"
<main class="wrap prose">
<h1>Make an app with Serenity Studio</h1>
<p>The easy way to make an app: <b>Serenity Studio</b> and its small, friendly language, <b>Serenity</b>.
No compiler, no setup. Write a few lines, press Run, and your app is on the screen.</p>
<p class="shot"><img src="shots/serenity-studio.png" alt="Serenity Studio for Windows"></p>

<h2>Where to get it</h2>
<ul>
<li><b>On HorizonOS 2.0</b> it's built in: open <b>Serenity Studio</b> from Start (or Activities on Omicron). Run starts your app right on the system.</li>
<li><b>On Windows</b>, get <a href="$studio">Serenity Studio for Windows</a>. Run opens your app in openHorizon, the open-source base of HorizonOS, in a window on your PC.</li>
</ul>

<h2>A whole app</h2>
<pre># Count the clicks.
window("Hello", 360, 240)
var clicks = 0

on draw
    clear(rgb(232, 245, 238))
    text(20, 20, "Hello from Serenity!", teal, 2)
    text(20, 80, "You clicked " + clicks + " times.", black)
end

on click(x, y)
    clicks = clicks + 1
    beep(440 + clicks * 20, 80)
end</pre>
<p>A Serenity program makes a window, keeps some variables and reacts to events: <code>on start</code>, <code>on tick</code> (30 times a second),
<code>on draw</code>, <code>on click</code>, <code>on move</code>, <code>on release</code> and <code>on key</code>.
It draws with <code>clear</code>, <code>rect</code>, <code>circle</code>, <code>line</code> and <code>text</code>, and keeps things between runs with <code>save</code> and <code>load</code>.
The Guide button in the Studio shows the whole language on one page.</p>
<p class="shot"><img src="shots/serenity-run.png" alt="The Paint example running in openHorizon, from Serenity Studio for Windows"></p>

<h2>Share it</h2>
<p><b>Export app</b> makes a <code>.hzapp</code> file, the same kind as every app in this store. It runs on HorizonOS 2.0:
copy it over and double-click it in Files. To put it in the store, send it with its <code>.ser</code> source as a pull request to
<a href="$repo">the store's repository</a>.</p>

<h2>Want more?</h2>
<p>Apps can also be written in C with the SDK: <a href="make.html">read how</a>. C apps run on ParadiseOS too, and can use files, pictures and sound directly.</p>
</main>
"@
Write-Page "serenity.html" (Page "Serenity Studio - HorizonOS Application Store" "" $body "Make apps for HorizonOS the easy way, with Serenity Studio and the Serenity language.")
Write-Host "site: index.html, make.html, serenity.html and $($apps.Count) app pages"
