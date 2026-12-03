void draw_3d() {
    gStyle->SetOptStat(0);

    TFile* f = TFile::Open("/home/onoda/D_ETCC/data/tpc_results.root");
    TTree* tpc = (TTree*)f->Get("tpc");
    int eventID;
    std::vector<double> *hitX=0, *hitY=0, *hitZ=0, *hitE=0;
    tpc->SetBranchAddress("eventID", &eventID);
    tpc->SetBranchAddress("hitX", &hitX);
    tpc->SetBranchAddress("hitY", &hitY);
    tpc->SetBranchAddress("hitZ", &hitZ);
    tpc->SetBranchAddress("hitE", &hitE);

    const int targetEvent = 984;
    for (Long64_t i = 0; i < tpc->GetEntries(); i++) {
        tpc->GetEntry(i);
        if (eventID != targetEvent) continue;
        int n = hitX->size();
        std::cout << "n = " << n << std::endl;

        double xmin=1e9,xmax=-1e9,ymin=1e9,ymax=-1e9,zmin=1e9,zmax=-1e9;
        for (int k = 0; k < n; k++) {
            xmin = std::min(xmin, (*hitX)[k]); xmax = std::max(xmax, (*hitX)[k]);
            ymin = std::min(ymin, (*hitY)[k]); ymax = std::max(ymax, (*hitY)[k]);
            zmin = std::min(zmin, (*hitZ)[k]); zmax = std::max(zmax, (*hitZ)[k]);
        }
        double pad = 2.0;

        TCanvas* c = new TCanvas("c", "", 1400, 650);
        c->Divide(2, 1);

        for (int view = 0; view < 2; view++) {
            c->cd(view + 1);
            TH3F* frame = new TH3F(Form("frame%d", view),
                Form("Event %d true track (%s);X [mm] (EricaNext);Y [mm] (EricaNext);Z (drift, from #mu-PIC) [mm]",
                     targetEvent, view == 0 ? "view 1" : "view 2"),
                2, xmin - pad, xmax + pad,
                2, ymin - pad, ymax + pad,
                2, zmin - pad, zmax + pad);
            frame->Draw();

            TPolyMarker3D* pm = new TPolyMarker3D(n);
            for (int k = 0; k < n; k++)
                pm->SetPoint(k, (*hitX)[k], (*hitY)[k], (*hitZ)[k]);
            pm->SetMarkerStyle(20);
            pm->SetMarkerSize(0.4);
            pm->SetMarkerColor(view == 0 ? kBlue + 1 : kRed + 1);
            pm->Draw();

            // 始点(index 0 = 一次電子生成点)を強調表示
            TPolyMarker3D* pmStart = new TPolyMarker3D(1);
            pmStart->SetPoint(0, (*hitX)[0], (*hitY)[0], (*hitZ)[0]);
            pmStart->SetMarkerStyle(29);
            pmStart->SetMarkerSize(2.2);
            pmStart->SetMarkerColor(kGreen + 2);
            pmStart->Draw();

            gPad->SetTheta(20);
            gPad->SetPhi(view == 0 ? 30 : 120);
        }

        c->SaveAs("/home/onoda/D_ETCC/plots/track3d_event984.png");
        break;
    }
}
