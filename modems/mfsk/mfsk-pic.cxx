// mfsk-pic.cxx -- MFSK's pictures, headless (SimpleDigi).
//
// NOT a copy. fldigi's file of the same name holds MFSK's picture windows
// (FLTK: receive and send windows, buttons, image file loading). mfsk.cxx
// #includes "mfsk-pic.cxx" and finds this file instead. What remains here,
// as members of the modem (fldigi kept one picture state for the program):
//   receive: the received picture goes to the modem's RxPicture
//            (modems/base/rx_picture.h), which hands each complete row to
//            the modem's event sink;
//   send:    send_picture() takes an RGB picture, as the send window's
//            "send colour" and "send grey" buttons did with a loaded file.

// ---- receive ----------------------------------------------------------------
void mfsk::updateRxPic(unsigned char data, int pos)
{
	picRx.pixel(data, pos);
}

void mfsk::showRxViewer(int W, int H)
{
	picRx.start(W, H);
}

// ---- send -------------------------------------------------------------------
void mfsk::set_picture_speed(int spp)
{
	tx_spp = (spp == 4 || spp == 2) ? spp : SAMPLES_PER_PIXEL;
}

bool mfsk::send_picture(const unsigned char *img, int W, int H, bool grey)
{
	if (!img || W <= 0 || H <= 0 || W > 4095 || H > 4095) return false;
	TXspp = tx_spp;
	if (!grey) {
		xmtpicbuff.assign((size_t)W * H * 3, 0);
		unsigned char *outbuf = xmtpicbuff.data();
		for (int iy = 0; iy < H; iy++) {   // each row is sent as its red, then green, then blue line
			int rowstart = iy * W * 3;
			for (int c = 0; c < 3; c++)
				for (int ix = 0; ix < W; ix++)
					outbuf[rowstart + c*W + ix] = img[rowstart + c + ix*3];
		}
		if (TXspp == 8)
			snprintf(picheader, PICHEADER, "\nSending Pic:%dx%dC;", W, H);
		else
			snprintf(picheader, PICHEADER, "\nSending Pic:%dx%dCp%d;", W, H, TXspp);
		xmtbytes = W * H * 3;
		color = true;
		rgb = 0;
	} else {
		xmtpicbuff.assign((size_t)W * H, 0);
		for (int i = 0; i < W*H; i++)
			xmtpicbuff[i] = (31 * img[i*3] + 61 * img[i*3 + 1] + 8 * img[i*3 + 2]) / 100;
		if (TXspp == 8)
			snprintf(picheader, PICHEADER, "\nSending Pic:%dx%d;", W, H);
		else
			snprintf(picheader, PICHEADER, "\nSending Pic:%dx%dp%d;", W, H, TXspp);
		xmtbytes = W * H;
		color = false;
	}
	col = 0;
	row = 0;
	pixelnbr = 0;
	// fldigi called start_tx() here: the host is already transmitting
	startpic = true;
	return true;
}
