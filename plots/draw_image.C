void draw_image() {
    gStyle->SetOptStat(0);
    gStyle->SetPalette(kBird);

    TFile* f = TFile::Open("/home/haruki/Geant4Tutorial/D_ETCC/data/tpc_results.root");
    TTree* tpc = (TTree*)f->Get("tpc");
    int eventID; bool triggered;
    std::vector<int> *imgXStrip=0, *imgXTime=0, *imgZStrip=0, *imgZTime=0;
    std::vector<double> *imgXE=0, *imgZE=0;
    tpc->SetBranchAddress("eventID", &eventID);
    tpc->SetBranchAddress("triggered", &triggered);
    tpc->SetBranchAddress("imgXStrip", &imgXStrip);
    tpc->SetBranchAddress("imgXTime", &imgXTime);
    tpc->SetBranchAddress("imgXE", &imgXE);
    tpc->SetBranchAddress("imgZStrip", &imgZStrip);
    tpc->SetBranchAddress("imgZTime", &imgZTime);
    tpc->SetBranchAddress("imgZE", &imgZE);

    const int targetEvent = 390;
    for (Long64_t i = 0; i < tpc->GetEntries(); i++) {
        tpc->GetEntry(i);
        if (eventID != targetEvent) continue;

        // Determine strip/time range for zoomed axes.
        int xsMin=1e9, xsMax=-1e9, xtMin=1e9, xtMax=-1e9;
        for (size_t k = 0; k < imgXStrip->size(); k++) {
            xsMin = std::min(xsMin, (*imgXStrip)[k]);
            xsMax = std::max(xsMax, (*imgXStrip)[k]);
            xtMin = std::min(xtMin, (*imgXTime)[k]);
            xtMax = std::max(xtMax, (*imgXTime)[k]);
        }
        int zsMin=1e9, zsMax=-1e9, ztMin=1e9, ztMax=-1e9;
        for (size_t k = 0; k < imgZStrip->size(); k++) {
            zsMin = std::min(zsMin, (*imgZStrip)[k]);
            zsMax = std::max(zsMax, (*imgZStrip)[k]);
            ztMin = std::min(ztMin, (*imgZTime)[k]);
            ztMax = std::max(ztMax, (*imgZTime)[k]);
        }

        int pad = 3;
        TH2D* hX = new TH2D("hX", Form("Event %d: X-plane track image;X strip;time bin (10ns)", eventID),
                             (xsMax - xsMin + 1 + 2*pad), xsMin - pad, xsMax + pad + 1,
                             (xtMax - xtMin + 1 + 2*pad), xtMin - pad, xtMax + pad + 1);
        TH2D* hZ = new TH2D("hZ", Form("Event %d: Z-plane track image;Z strip;time bin (10ns)", eventID),
                             (zsMax - zsMin + 1 + 2*pad), zsMin - pad, zsMax + pad + 1,
                             (ztMax - ztMin + 1 + 2*pad), ztMin - pad, ztMax + pad + 1);

        for (size_t k = 0; k < imgXStrip->size(); k++)
            hX->Fill((*imgXStrip)[k], (*imgXTime)[k], (*imgXE)[k]);
        for (size_t k = 0; k < imgZStrip->size(); k++)
            hZ->Fill((*imgZStrip)[k], (*imgZTime)[k], (*imgZE)[k]);

        TCanvas* c = new TCanvas("c", "", 1400, 650);
        c->Divide(2, 1);
        c->cd(1);
        hX->GetZaxis()->SetTitle("Energy [keV]");
        hX->Draw("COLZ");
        c->cd(2);
        hZ->GetZaxis()->SetTitle("Energy [keV]");
        hZ->Draw("COLZ");
        c->SaveAs("/tmp/claude-1000/-home-haruki-Geant4Tutorial-D-ETCC/5dc02aac-2312-4006-ad70-fb2dcaaddbd3/scratchpad/track_image_event390.png");
        break;
    }
}
