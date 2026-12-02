void draw_rawtrack() {
    gStyle->SetOptStat(0);

    TFile* f = TFile::Open("/home/haruki/Geant4Tutorial/D_ETCC/data/tpc_results.root");
    TTree* tpc = (TTree*)f->Get("tpc");
    int eventID;
    std::vector<int> *imgXStrip=0, *imgXTime=0, *imgZStrip=0, *imgZTime=0;
    std::vector<double> *imgXE=0, *imgZE=0;
    tpc->SetBranchAddress("eventID", &eventID);
    tpc->SetBranchAddress("imgXStrip", &imgXStrip);
    tpc->SetBranchAddress("imgXTime", &imgXTime);
    tpc->SetBranchAddress("imgXE", &imgXE);
    tpc->SetBranchAddress("imgZStrip", &imgZStrip);
    tpc->SetBranchAddress("imgZTime", &imgZTime);
    tpc->SetBranchAddress("imgZE", &imgZE);

    const int targetEvent = 432;
    for (Long64_t i = 0; i < tpc->GetEntries(); i++) {
        tpc->GetEntry(i);
        if (eventID != targetEvent) continue;

        TGraph* gX = new TGraph();
        TGraph* gZ = new TGraph();
        for (size_t k = 0; k < imgXStrip->size(); k++)
            gX->SetPoint(k, (*imgXStrip)[k], (*imgXTime)[k]);
        for (size_t k = 0; k < imgZStrip->size(); k++)
            gZ->SetPoint(k, (*imgZStrip)[k], (*imgZTime)[k]);

        std::cout << "X raw cells: " << imgXStrip->size() << ", Z raw cells: " << imgZStrip->size() << std::endl;

        TCanvas* c = new TCanvas("c", "", 1400, 650);
        c->Divide(2, 1);
        c->cd(1);
        gX->SetTitle(Form("Event %d: X-plane RAW (no threshold);X strip;time bin (10ns)", eventID));
        gX->SetMarkerStyle(20);
        gX->SetMarkerSize(0.5);
        gX->Draw("AP");
        c->cd(2);
        gZ->SetTitle(Form("Event %d: Z-plane RAW (no threshold);Z strip;time bin (10ns)", eventID));
        gZ->SetMarkerStyle(20);
        gZ->SetMarkerSize(0.5);
        gZ->Draw("AP");
        c->SaveAs("/home/haruki/Geant4Tutorial/D_ETCC/plots/rawtrack_event432_v2.png");
        break;
    }
}
