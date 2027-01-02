// Before pictures are sent with a post: make large photos smaller, and write photos anew so that
// what a camera stores in them (the place, the time, the phone) stays behind. Without this script
// the form still works; the server then takes that data out itself and refuses a file over 1 MB.
const MAX_BYTES = 1000000;
const MAX_SIDE = 1600;

async function shrink(file) {
  const photo = file.type === 'image/jpeg' || file.type === 'image/webp';
  if (!photo && !(file.type === 'image/png' && file.size > MAX_BYTES)) return file;
  try {
    const bitmap = await createImageBitmap(file, { imageOrientation: 'from-image' });
    let side = MAX_SIDE;
    for (let quality = 0.85; ; quality -= 0.15, side *= 0.8) {
      const scale = Math.min(1, side / Math.max(bitmap.width, bitmap.height));
      const canvas = document.createElement('canvas');
      canvas.width = Math.round(bitmap.width * scale);
      canvas.height = Math.round(bitmap.height * scale);
      const pen = canvas.getContext('2d');
      pen.fillStyle = '#fff';
      pen.fillRect(0, 0, canvas.width, canvas.height);
      pen.drawImage(bitmap, 0, 0, canvas.width, canvas.height);
      const blob = await new Promise((done) => canvas.toBlob(done, 'image/jpeg', quality));
      if (blob && (blob.size <= MAX_BYTES || quality < 0.45)) return new File([blob], file.name.replace(/\.\w+$/, '') + '.jpg', { type: 'image/jpeg' });
    }
  } catch { return file; }
}

for (const input of document.querySelectorAll('input[type=file][name=pictures]')) {
  input.addEventListener('change', async () => {
    const button = input.form.querySelector('button.solid');
    const note = input.parentElement.querySelector('small');
    if (button) button.disabled = true;
    const ready = new DataTransfer();
    for (const file of [...input.files].slice(0, 4)) ready.items.add(await shrink(file));
    input.files = ready.files;
    if (note) note.textContent = `${ready.files.length} ${ready.files.length === 1 ? 'picture' : 'pictures'} ready: ${[...ready.files].map((f) => `${Math.round(f.size / 1024)} KB`).join(', ')}.`;
    if (button) button.disabled = false;
  });
}
