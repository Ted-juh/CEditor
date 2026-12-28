/**
 * The DPD model a save writes into the profile (`dpdModel`), so the designer opens that next time.
 *
 * Not for a profile converted on opening and saved unedited: converting a generated profile is exact
 * (CE/web/test/dpdConvertedModels.test.js), so its model is the profile itself, and embedding it
 * stored the profile twice. An unedited KRONOS drum kit saved as an 18.4 MB profile carrying a 7.2 MB
 * copy of its model.
 */
export function modelToEmbed({ converted, openingJson, model }) {
  if (converted && model != null && JSON.stringify(model) === openingJson) return undefined;
  return model;
}

// The emitter groups identical controller wires and generates names such as cc7.
// On save, keep each unchanged wire's original name, including distinct aliases
// for two parameters on the same controller. SysEx shape names are editable.
export function preserveRecipeNames(saved, previous) {
  if (!previous?.messageRecipes?.length) return;
  const oldRecipes = new Map(previous.messageRecipes.map(r => [r.id, r]));
  const oldNames = new Map((previous.parameters ?? []).map(p => [p.id, p.messageRecipe]));
  const recipes = new Map(saved.messageRecipes.map(r => [r.id, r]));
  const names = new Map();
  for (const p of saved.parameters) {
    const recipe = recipes.get(p.messageRecipe);
    if (!recipe || !['cc', 'nrpn', 'rpn'].includes(recipe.kind)) continue;
    const old = oldRecipes.get(oldNames.get(p.id));
    // Never take the ID of a different emitted recipe or undo a controller edit.
    if (old && !recipes.has(old.id) && sameWire(old, recipe)) p.messageRecipe = old.id;
    if (!names.has(recipe.id)) names.set(recipe.id, new Set());
    names.get(recipe.id).add(p.messageRecipe);
  }
  // A nested action can still use the generated ID after all parameters
  // switched to authored aliases. Only walk the profile if an ID could disappear.
  if (Array.from(names).some(([id, ids]) => !ids.has(id))) keepReferencedIds(saved, names);
  saved.messageRecipes = saved.messageRecipes.flatMap(recipe => {
    const ids = names.get(recipe.id);
    return ids ? Array.from(ids, id => ({ ...recipe, id })) : [recipe];
  });
}

function keepReferencedIds(value, names) {
  if (!value || typeof value !== 'object') return;
  const id = value.messageRecipe;
  if (id) names.get(id)?.add(id);
  for (const child of Object.values(value)) keepReferencedIds(child, names);
}

function sameWire(old, recipe) {
  // These are flat controller recipes. The engine defaults a missing value to the encoded value.
  const original = { value: '$encodedValue', ...old };
  return Object.keys(original).length === Object.keys(recipe).length
    && Object.keys(recipe).every(key => key === 'id' || original[key] === recipe[key]);
}
