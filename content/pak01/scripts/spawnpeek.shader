// Flat coloured silhouette used by the in-game spawn peek overlay.
// rgbGen entity / alphaGen entity take both the colour and the opacity from
// refEntity_t::shaderRGBA, so cgame can tint the ghost green (spawn possible)
// or red (spawn excluded), and draw the item marker faint while its timer runs.

spawnpeek_ghost
{
	sort 8
	{
		map $whiteimage
		rgbGen entity
		alphaGen entity
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
	}
}

// Coloured probability field drawn on the floor around the spawn points.
// Per vertex colours come from polyVert_t::modulate, so one polygon can fade.
spawnpeek_heat
{
	polygonOffset
	{
		map $whiteimage
		rgbGen vertex
		alphaGen vertex
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
	}
}
