void draw_hitmap() {
    gStyle->SetOptStat(0);

    const double kThresholdKeV = -1e9; // 既にステージ1/2の閾値判定済みなので追加フィルタ不要
    const double kStripMin = 0, kStripMax = 1536;  // 通し番号の固定範囲 (μ-PIC 4枚 x 384本、アノード/カソード共通)
    const double kTimeMin = 0, kTimeMax = 1024;    // タイムビンの固定範囲 (kNumTimeBins)

    TFile* f = TFile::Open("/home/onoda/D_ETCC/data/tpc_results.root");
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

    const int targetEvent = 984;
    for (Long64_t i = 0; i < tpc->GetEntries(); i++) {
        tpc->GetEntry(i);
        if (eventID != targetEvent) continue;

        TGraph* gX = new TGraph();
        TGraph* gZ = new TGraph();
        int nx = 0, nz = 0;
        for (size_t k = 0; k < imgXStrip->size(); k++) {
            if ((*imgXE)[k] <= kThresholdKeV) continue;
            gX->SetPoint(nx++, (*imgXStrip)[k], (*imgXTime)[k]);
        }
        for (size_t k = 0; k < imgZStrip->size(); k++) {
            if ((*imgZE)[k] <= kThresholdKeV) continue;
            gZ->SetPoint(nz++, (*imgZStrip)[k], (*imgZTime)[k]);
        }
        std::cout << "X hits above threshold: " << nx << ", Z hits above threshold: " << nz << std::endl;

        TCanvas* c = new TCanvas("c", "", 1400, 650);
        c->Divide(2, 1);

        c->cd(1);
        TH2F* frameX = new TH2F("frameX", Form("Event %d: anode hit map (trigger-confirmed);anode strip (EricaNext numbering);time bin (10ns)", eventID),
                                 10, kStripMin, kStripMax, 10, kTimeMin, kTimeMax);
        frameX->Draw();
        gX->SetMarkerStyle(21);
        gX->SetMarkerSize(1.2);
        gX->SetMarkerColor(kBlack);
        gX->Draw("P SAME");

        c->cd(2);
        TH2F* frameZ = new TH2F("frameZ", Form("Event %d: cathode hit map (trigger-confirmed);cathode strip (EricaNext numbering);time bin (10ns)", eventID),
                                 10, kStripMin, kStripMax, 10, kTimeMin, kTimeMax);
        frameZ->Draw();
        gZ->SetMarkerStyle(21);
        gZ->SetMarkerSize(1.2);
        gZ->SetMarkerColor(kBlack);
        gZ->Draw("P SAME");

        c->SaveAs("/home/onoda/D_ETCC/plots/hitmap_event984.png");
        break;
    }
}
