(() => {
  'use strict';

  const emptyPixel = 256;
  const groundLayer = 0;
  const structureLayer = 1;
  const objectLayer = 2;
  const roofLayer = 3;
  const shadeLayer = 4;
  const structureOffset = 157;
  const accessoryOffset = 413;
  const firstPlant = 39;
  const lastPlant = 54;
  const firstCanopy = accessoryOffset + 16;
  const mediumWaterGlyph = ['10001', '11011', '10101', '10001', '10001'];
  const deepWaterGlyph = ['1110', '1001', '1001', '1001', '1110'];

  function renderIndexed(model, visible) {
    const { width, height, stride, cells, atlas } = model;
    if (!Number.isInteger(width) || width < 1 || width > 56 || !Number.isInteger(height) || height < 1 || height > 56 ||
        !Number.isInteger(stride) || stride < 5 || cells?.length !== width * height * stride ||
        atlas?.tileWidth !== 16 || atlas.tileHeight !== 14 || !atlas.indices || !atlas.shadow) {
      throw new Error('JA1 indexed terrain data is unavailable.');
    }
    const { tileWidth, tileHeight, columns, classes, shadow } = atlas;
    const pixelWidth = width * tileWidth;
    const pixelHeight = height * tileHeight;
    const pixels = new Uint16Array(pixelWidth * pixelHeight);
    pixels.fill(emptyPixel);
    const showGround = visible.has(groundLayer);
    const showStructures = visible.has(structureLayer);
    const showObjects = visible.has(objectLayer);
    const showRoofs = visible.has(roofLayer);
    const showShade = visible.has(shadeLayer);
    const placedCrates = new Map((model.placements ?? []).filter(group => group.kind === 'crate')
      .flatMap(group => group.rows.filter(row => row.index != null).map(row => [row.index * stride, row.structureId])));
    const structureAt = at => placedCrates.get(at) ?? cells[at + structureLayer];
    const containers = new Set([...(model.crateIdsByTileset?.[model.environment] ?? []), ...(model.containerIds ?? [])]);
    const isContainer = (at, structure) => placedCrates.has(at) || containers.has(structure);

    function drawTile(id, x, y) {
      if (id < 0 || id >= atlas.count) return;
      const left = Math.max(0, x), right = Math.min(pixelWidth, x + tileWidth);
      const top = Math.max(0, y), bottom = Math.min(pixelHeight, y + tileHeight);
      const sourceX = id % columns * tileWidth + left - x;
      const sourceY = Math.floor(id / columns) * tileHeight + top - y;
      for (let py = top, sourceRow = sourceY; py < bottom; py++, sourceRow++) {
        let source = sourceX + sourceRow * atlas.width;
        let target = left + py * pixelWidth;
        for (let px = left; px < right; px++, source++, target++) {
          if (atlas.rgba[source * 4 + 3]) pixels[target] = atlas.indices[source];
        }
      }
    }

    function drawShade(id, x, y) {
      const definition = id * 3;
      if (id < 0 || definition >= shadow.definitions.length) return;
      const mask = shadow.definitions[definition] * tileWidth * tileHeight;
      x += shadow.definitions[definition + 1];
      y += shadow.definitions[definition + 2];
      const left = Math.max(0, x), right = Math.min(pixelWidth, x + tileWidth);
      const top = Math.max(0, y), bottom = Math.min(pixelHeight, y + tileHeight);
      for (let py = top; py < bottom; py++) {
        let source = mask + (py - y) * tileWidth + left - x;
        let target = left + py * pixelWidth;
        for (let px = left; px < right; px++, source++, target++) {
          const value = shadow.masks[source];
          if (value === 23) {
            if (pixels[target] !== emptyPixel) pixels[target] = shadow.lookup[pixels[target]];
            else if (model.brushPreview) pixels[target] = 1;
          } else if (value !== 0) {
            pixels[target] = value;
          }
        }
      }
    }

    function drawWaterDepth(tile, x, y) {
      if (tile < 151 || tile > 156) return;
      const deep = tile >= 154;
      const glyph = deep ? deepWaterGlyph : mediumWaterGlyph;
      const width = glyph[0].length;
      x += Math.floor((tileWidth - width) / 2);
      y += Math.floor((tileHeight - glyph.length) / 2);
      for (let row = 0; row < glyph.length; row++) {
        for (let col = 0; col < width; col++) {
          if (glyph[row][col] !== '1') continue;
          const at = (y + row) * pixelWidth + x + col;
          pixels[at + pixelWidth + 1] = 1;
        }
      }
      for (let row = 0; row < glyph.length; row++) {
        for (let col = 0; col < width; col++) {
          if (glyph[row][col] === '1') pixels[(y + row) * pixelWidth + x + col] = deep ? 232 : 230;
        }
      }
    }

    function visitCells(draw) {
      for (let row = 0; row < height; row++) {
        const y = row * tileHeight;
        let at = row * width * stride;
        for (let column = 0; column < width; column++, at += stride) {
          draw(at, column * tileWidth, y);
        }
      }
    }

    // JA1 draws the ground and low scenery, then shadows, before standing scenery.
    visitCells((at, x, y) => {
      const structure = structureAt(at);
      const roof = showRoofs ? cells[at + roofLayer] : 0;
      const object = cells[at + objectLayer];
      if (showGround && (!showRoofs || roof === 115 ||
          (atlas.groundUnderStructure[showStructures ? structure : 0] && atlas.groundUnderRoof[roof]))) {
        const ground = cells[at + groundLayer];
        drawTile(ground, x, y);
        if (model.editorDepthLabels) drawWaterDepth(ground, x, y);
      }
      if (showStructures && structure && !isContainer(at, structure) && classes.structure[structure] <= 5 && roof !== 115) {
        drawTile(structureOffset + structure, x, y);
      }
      if (showObjects && object && classes.object[object] <= 11) {
        drawTile(accessoryOffset + object, x, y);
      }
    });

    if (showShade) visitCells((at, x, y) => {
      const id = cells[at + shadeLayer] & 127;
      if (id < 64) {
        drawShade(id, x + 2, y - 2);
        drawShade(id - 1, x - 14, y - 2);
        drawShade(id - 2, x + 2, y - 16);
        drawShade(id - 3, x - 14, y - 16);
      } else if (id < 99) {
        drawShade(id, x, y);
      }
    });

    if (showStructures) visitCells((at, x, y) => {
      const structure = structureAt(at);
      if (isContainer(at, structure)) return;
      const roof = cells[at + roofLayer];
      const type = classes.structure[structure];
      if (type === 6 && structure >= firstPlant && structure <= lastPlant) {
        const canopy = firstCanopy + 3 * (structure - firstPlant);
        drawTile(structureOffset + structure, x + 2, y - 2);
        drawTile(canopy + 1, x + 2, y - 16);
        drawTile(canopy, x - 14, y - 16);
        drawTile(canopy + 2, x - 14, y - 2);
      } else if (type > 6 && (!showRoofs || atlas.groundUnderRoof[roof])) {
        const offset = structure >= 131;
        drawTile(structureOffset + structure, offset ? x - 2 : x, offset ? y - 1 : y);
      }
    });

    if (showObjects || showRoofs) visitCells((at, x, y) => {
      const object = cells[at + objectLayer];
      const roof = cells[at + roofLayer];
      if (showObjects && object >= 64) drawTile(accessoryOffset + object, x, y);
      if (showRoofs && roof > 80 && roof !== 115) drawTile(accessoryOffset + roof, x, y);
    });

    // Keep editable containers visible even under a roof or with scenery hidden.
    visitCells((at, x, y) => {
      const structure = structureAt(at);
      if (!isContainer(at, structure)) return;
      const offset = structure >= 131 && classes.structure[structure] > 6;
      drawTile(structureOffset + structure, offset ? x - 2 : x, offset ? y - 1 : y);
    });

    return { pixels, width: pixelWidth, height: pixelHeight };
  }

  // JA1 loc_1110C checks the 300 ms counter inside the 200 ms branch.
  // The slow band therefore advances every other tick. Both rotate left.
  const cycleMs = 200;
  const cycling = index => index >= 0xa5 && index <= 0xb2;
  function cycleColors(base, tick) {
    const colors = Uint8Array.from(base);
    for (let i = 0xa5; i <= 0xb2; i++) {
      const fast = i >= 0xac, first = fast ? 0xac : 0xa5;
      const source = first + (i - first + (fast ? tick : Math.floor(tick / 2))) % 7;
      colors.set(base.subarray(3 * source, 3 * source + 3), 3 * i);
    }
    return colors;
  }

  // Retain the composited indices so a palette change never needs another
  // pass over the map layers, shadows, or water labels.
  function paintPixels(context, image, pixels, colors, cycleOnly = false) {
    let animated = false;
    for (let i = 0; i < pixels.length; i++) {
      const index = pixels[i];
      if (cycling(index)) animated = true;
      else if (cycleOnly || index === emptyPixel) continue;
      const pixel = 4 * i, color = 3 * index;
      image.data[pixel] = colors[color];
      image.data[pixel + 1] = colors[color + 1];
      image.data[pixel + 2] = colors[color + 2];
      image.data[pixel + 3] = 255;
    }
    if (!cycleOnly || animated) context.putImageData(image, 0, 0);
    return animated;
  }

  function render({ canvas, model, visible, colors = model.atlas.colors }) {
    const scene = renderIndexed(model, visible);
    if (canvas.width !== scene.width) canvas.width = scene.width;
    if (canvas.height !== scene.height) canvas.height = scene.height;
    const context = canvas.getContext('2d');
    const image = context.createImageData(scene.width, scene.height);
    if (paintPixels(context, image, scene.pixels, colors))
      return next => paintPixels(context, image, scene.pixels, next, true);
  }

  // Render the brush once at native resolution. Leave room around its anchor
  // for the original canopy, scenery offsets and shadow masks.
  function renderBrush(canvas, model, layer, value, colors) {
    const width = 3, height = 4, stride = model.stride;
    const cells = new Int16Array(width * height * stride);
    for (let at = 0; at < cells.length; at += stride) {
      cells[at + groundLayer] = -1;
      cells[at + shadeLayer] = 99;
    }
    cells[(2 * width + 1) * stride + layer.id] = value;
    return render({ canvas, colors, visible: new Set([layer.id]), model: {
      width, height, stride, cells, atlas: model.atlas, brushPreview: true,
      editorDepthLabels: model.editorDepthLabels,
    } });
  }

  const preview = { render, renderIndexed, renderBrush, cycleMs, cycleColors, cycling, paintPixels };
  if (typeof module === 'object') module.exports = preview;
  else window.JAMapPreview = preview;
})();
