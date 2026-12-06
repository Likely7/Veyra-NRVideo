# PSN Account ID for PS5 Remote Play / PSN Account ID for PS5 Remote Play

[English](#english) | [Simplified Chinese](#简体中文)

## English

Pairing Veyra with a PS5 needs the **Account ID** of a PSN user who has signed in on that console, plus the 8-digit code the PS5 shows under **Settings → System → Remote Play → Link Device**. The Account ID is a number, usually written in Base64 (12 characters, e.g. `FYHpffQQIhE=`). It is not a password, and you only need it once: it never changes.

### Get it with Sony's own sign-in, never a third-party site
Enter your password only on Sony's sign-in page (`my.account.sony.com`).

1. **chiaki-ng** is the open-source Remote Play client Veyra's PS5 streaming is built on. In its console registration dialog, sign in to PlayStation and copy the Account ID. [chiaki-ng repository](https://github.com/chiaki-ng/chiaki-ng)

Then paste the ID into Veyra's **PSN Account ID** field and enter the 8-digit code.

### Never paste your NPSSO cookie anywhere
Some Account ID lookup websites ask for your **NPSSO** cookie (from `ca.account.sony.com/api/v1/ssocookie`). That cookie **is your signed-in session**: whoever has it can act as you on PSN and read your purchases, email and real name. Veyra 2.1.6–2.2.0 linked to such a site (PSNTools, which requires the NPSSO to register). If you pasted your NPSSO there or anywhere else, open your PlayStation account settings, choose **Sign out of all devices**, change your password and turn on 2-step verification.

## Simplified Chinese

Pairing Veyra to PS5 requires the **Account ID** of a PSN user logged in on the console, and the PS5's 8-digit pairing code displayed in **Settings → System → Remote Play → Linked Devices**. Account ID is a number, usually written as Base64 (12 characters, e.g. `FYHpffQQIhE=`). It's not a password, you only need to get it once: it never changes.

### Only use Sony's official login to obtain it, do not use third-party websites
Please only log in to the Sony login page (`my.account.sony.com`) Enter the password.

1. **chiaki-ng** is the open source client that Veyra's PS5 streaming is based on. Log in to PlayStation in its console registration window and copy the auto-filled Account ID. [chiaki-ng project page](https://github.com/chiaki-ng/chiaki-ng)

Then paste the ID into Veyra's **PSN Account ID** field and enter the 8-digit pairing code.

### Never paste NPSSO cookies anywhere
Some Account ID lookup sites will ask you for the **NPSSO** cookie (from `ca.account.sony.com/api/v1/ssocookie`). This cookie is your login session: someone with it can use PSN as you and read your purchase history, email address, and real name. Veyra 2.1.6–2.2.0 linked to such a site (PSNTools, NPSSO is required during registration). If you've pasted NPSSO there or elsewhere, open your PlayStation account settings, select **Sign out from all devices**, change your password, and turn on two-step verification.
