# Selling HoSTage and CONspire

Michael's decisions, 2026-12-29:

- **Payhip** sells both programs. It takes the payment, sends the buyer a licence key, and
  collects and pays the EU and UK VAT.
- **Prices**, each a one-time purchase: **HoSTage Pro €29.99**, **CONspire Pro €39.99**.
- **Plan:** Payhip's free plan (no monthly fee, 5% of each sale, plus Stripe's or PayPal's own
  fee). The $29-a-month plan (2%) pays for itself only above about 30 sales a month.
- **No server.** Payhip hands each buyer the next key from a list made in advance.

## How a sale works

1. A buyer pays on Payhip.
2. Payhip sends them the next unused key from the list for that product.
3. They paste it into Help → Licence (CONspire) or the Licence page (HoSTage). The program checks
   it offline, against the public key built into it; nothing goes online, ever.

Payhip keeps the list of which order got which key. A key carries no name: it reads as
"Licence #000123", and Payhip's order list says who bought number 123.

## The keys

Payhip accepts keys of at most 100 characters, one per line, up to 10,000 at a time. The
original licence codes (MO1, RSA) are about 630 characters, so these are **short codes**: "M2" and 95
characters, signed with Ed25519 (`CE/core/licensing/include/cl/Licence.h` describes the format).
Nobody can make one without the private key. A short code works only for the product it was made
for: a HoSTage key does not unlock CONspire.

### Once: make the key pair

On your own PC, in a folder outside the repository (and backed up: lose the private key and no new
keys can be made, though every key already sold keeps working):

```powershell
LicenceTool keypair --short --out C:\keys\conspire-shop
```

That writes `public.key` (goes into the programs) and `private.key` (never leaves that folder,
never goes into the repository, never goes to Payhip).

One pair serves both programs: the product id inside each key keeps them apart.

### Each time the list runs low: make a batch

```powershell
LicenceTool batch --key C:\keys\conspire-shop\private.key --product <product id> --from 1 --count 1000 --out hostage-1-1000.txt
```

- `--product`: the program's product id (below).
- `--from`: the first number. **Never use a number twice for the same product.** The tool says
  where to start next time; write it down beside the keys (for example in `C:\keys\conspire-shop\next.txt`).
- `--count`: at most 10,000, Payhip's limit for one upload.
- Each key is checked against `public.key` before the file is written.

Then on Payhip: the product → License keys → **Pre-generated keys** → paste or upload the file.
Payhip warns when the list runs low.

### Product ids

| Program | Product id | Where the public key goes |
| --- | --- | --- |
| CONspire | `3F888CA7-418D-4AAE-A2B0-AACAB25AF2DA` | the build setting `CONSPIRE_LICENCE_PUBLIC_KEY` |
| HoSTage | **still to fix** (see below) | `licencePublicKey` of the Host Project |

A program can carry both kinds of public key, the RSA key and the short key, with a `;` between
them; it then accepts both kinds of code.

**Still to do before HoSTage is sold:** HoSTage takes its product id and public key from its Host
Project, which makes a new random id on each new install. The HoSTage that is sold needs a fixed
product id and the public key built in, like CONspire.

## Setting up Payhip (Michael)

1. Sign up at payhip.com: business details, KvK and VAT number, payout account (Stripe or
   PayPal).
2. Read the current terms on who pays sales tax for buyers outside the EU and UK.
3. Two products, "HoSTage Pro" (€29.99) and "CONspire Pro" (€39.99), type digital product /
   software, each with **License keys: pre-generated**, and the first batch of keys uploaded.
4. The download: the installer, or a link to where it is.
5. Make one test purchase of each (Payhip has a test mode, or a 100% discount code) and paste the
   key into the program.

## What a key is not

- Not an expiry: a key never stops working. `--updates-until` is the only date a key can carry,
  and it only decides which later versions it includes.
- Not online: nothing checks a key with Payhip or anyone else.
- Not a seat count Payhip knows of: each key allows 3 machines, counted on the machine itself.
